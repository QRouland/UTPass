#include <QtTest>
#include <QTemporaryDir>
#include <QSignalSpy>
#include <QProcess>
#include <QStandardPaths>
#include <QCryptographicHash>
#include <sys/stat.h>
#include <functional>
#include "../../plugins/Git/git.h"
#include "test_servers.h"

class VerificationJob : public GitJob
{
public:
    VerificationJob() : GitJob(HTTP{}) {}
    using GitJob::configureVerification;
};

// Creates a bare repository whose HEAD points to "master" and pushes a
// commit with a password file to the given branch only.
static bool makeBareRepo(const QString &repo, const QString &work, const QString &branch)
{
    auto git = [](const QStringList & args) { return QProcess::execute("git", args) == 0; };
    return git({"init", "--bare", repo}) &&
           git({"-C", repo, "symbolic-ref", "HEAD", "refs/heads/master"}) &&
           git({"init", work}) &&
           git({"-C", work, "checkout", "-b", branch}) &&
           QFile(work + "/site.gpg").open(QIODevice::WriteOnly) &&
           git({"-C", work, "add", "site.gpg"}) &&
           git({"-C", work, "-c", "user.name=Test", "-c", "user.email=test@example.com", "commit", "-m", "initial"}) &&
           git({"-C", work, "push", repo, branch});
}

// Creates a bare repository dir/remote.git with one commit on "main", clones it
// to dir/store and then pushes a second commit adding new.gpg to the remote, so
// the store is exactly one fast-forward behind. Point the store's origin at a
// server with setOrigin() before pulling.
static bool makeStoreBehindRemote(const QString &dir)
{
    auto git = [](const QStringList & args) { return QProcess::execute("git", args) == 0; };
    const QString repo = dir + "/remote.git", work = dir + "/work";
    if (!makeBareRepo(repo, work, "main") || !git({"clone", "-q", "-b", "main", repo, dir + "/store"}))
        return false;
    QFile added(work + "/new.gpg");
    if (!added.open(QIODevice::WriteOnly))
        return false;
    added.close();
    return git({"-C", work, "add", "new.gpg"}) &&
           git({"-C", work, "-c", "user.name=Test", "-c", "user.email=test@example.com", "commit", "-q", "-m", "second"}) &&
           git({"-C", work, "push", "-q", repo, "main"});
}

static bool setOrigin(const QString &store, const QString &url)
{
    return QProcess::execute("git", {"-C", store, "remote", "set-url", "origin", url}) == 0;
}

// Waits for the pull started on git to finish. Returns the failure message, or
// an empty string when the pull succeeded.
static QString waitForPull(Git &git, std::function<bool()> startPull)
{
    QSignalSpy success(&git, &Git::pullSucceed);
    QSignalSpy failure(&git, &Git::pullFailed);
    if (!startPull())
        return "pull did not start";
    if (!QTest::qWaitFor([&] { return success.count() + failure.count() > 0; }, 30000))
        return "pull timed out";
    return failure.isEmpty() ? QString() : failure.at(0).at(1).toString();
}

// Puts a client key pair and a known_hosts file into the app's SSH directory
// (the test-mode AppDataLocation) and removes them again when it goes out of
// scope, so other tests start without keys.
class SshFilesGuard
{
public:
    explicit SshFilesGuard(Git &git) : m_files{git.property("privKey").toString(), git.property("pubKey").toString(),
                git.knownHostsPath()}
    {
        removeAll(); // leftovers from an interrupted run
    }
    ~SshFilesGuard()
    {
        removeAll();
    }
private:
    QStringList m_files;
    void removeAll()
    {
        for (const QString &file : m_files) QFile::remove(file);
    }
};

class GitTest : public QObject
{
    Q_OBJECT
private slots:
    void initTestCase()
    {
        QStandardPaths::setTestModeEnabled(true);
    }
    void keys();
    void pullFailure();
    void pullDirty();
    void pullHttpFastForward();
    void pullHttpPassFastForward();
    void pullHttpPassWrongPassword();
    void pullSshFastForward();
    void pullSshUnknownHostKey();
    void pullCredentialsMismatch();
    void cloneDestination();
    void cloneUnbornRemoteHead();
    void cloneUnbornRemoteHeadMultipleBranches();
    void cloneEmptyRepository();
    void knownHosts();
};

void GitTest::keys()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    Git git;
    QString privatePath = git.property("privKey").toString();
    QString publicPath = git.property("pubKey").toString();
    QVERIFY(privatePath.endsWith("/id_rsa"));
    QVERIFY(publicPath.endsWith("/id_rsa.pub"));
    QVERIFY(!QFile::exists(privatePath));
    QFile source(dir.filePath("source"));
    QVERIFY(source.open(QIODevice::WriteOnly));
    QCOMPARE(source.write("secret"), qint64(6));
    source.close();
    QVERIFY(git.importSshKey(QUrl::fromLocalFile(source.fileName()), true));
    struct stat info;
    QCOMPARE(::stat(QFile::encodeName(privatePath).constData(), &info), 0);
    QCOMPARE(int(info.st_mode & 0777), 0600);
    QVERIFY(!git.importSshKey(QUrl::fromLocalFile(source.fileName()), true));
    QVERIFY(QFile::remove(privatePath));
}

void GitTest::pullFailure()
{
    QTemporaryDir dir;
    Git git;
    QSignalSpy failure(&git, &Git::pullFailed);
    QSignalSpy success(&git, &Git::pullSucceed);
    QVERIFY(git.pullSshKey(dir.path(), ""));
    QTRY_COMPARE(failure.count(), 1);
    QCOMPARE(success.count(), 0);
    QVERIFY(failure.at(0).at(0).toInt() != 0);
    QVERIFY(!failure.at(0).at(1).toString().isEmpty());
}

void GitTest::cloneDestination()
{
    QTemporaryDir dir;
    QString repo = dir.filePath("repo");
    QVERIFY(makeBareRepo(repo, dir.filePath("work"), "master"));
    QString destination = dir.filePath("existing");
    QVERIFY(QDir().mkdir(destination));
    QFile marker(destination + "/marker");
    QVERIFY(marker.open(QIODevice::WriteOnly));
    marker.write("keep");
    marker.close();
    Git git;
    QSignalSpy failure(&git, &Git::cloneFailed);
    QSignalSpy success(&git, &Git::cloneSucceed);
    QVERIFY(git.cloneHttp(repo, destination));
    QTRY_COMPARE(success.count(), 1);
    QCOMPARE(failure.count(), 0);
    QVERIFY(!marker.exists());
    QVERIFY(QFileInfo::exists(destination + "/.git"));
}

void GitTest::cloneUnbornRemoteHead()
{
    QTemporaryDir dir;
    QString repo = dir.filePath("repo");
    QVERIFY(makeBareRepo(repo, dir.filePath("work"), "main"));
    QString destination = dir.filePath("store");
    Git git;
    QSignalSpy failure(&git, &Git::cloneFailed);
    QSignalSpy success(&git, &Git::cloneSucceed);
    QVERIFY(git.cloneHttp(repo, destination));
    QTRY_COMPARE(success.count() + failure.count(), 1);
    QCOMPARE(failure.count(), 0);
    QVERIFY(QFileInfo::exists(destination + "/site.gpg"));
    QProcess branch;
    branch.start("git", {"-C", destination, "rev-parse", "--abbrev-ref", "HEAD@{upstream}"});
    QVERIFY(branch.waitForFinished());
    QCOMPARE(branch.readAllStandardOutput().trimmed(), QByteArray("origin/main"));
}

// With several branches and a missing remote HEAD, "main" must be preferred.
void GitTest::cloneUnbornRemoteHeadMultipleBranches()
{
    QTemporaryDir dir;
    QString repo = dir.filePath("repo");
    QString work = dir.filePath("work");
    QVERIFY(makeBareRepo(repo, work, "main"));
    QCOMPARE(QProcess::execute("git", {"-C", work, "push", repo, "main:feature"}), 0);
    QString destination = dir.filePath("store");
    Git git;
    QSignalSpy failure(&git, &Git::cloneFailed);
    QSignalSpy success(&git, &Git::cloneSucceed);
    QVERIFY(git.cloneHttp(repo, destination));
    QTRY_COMPARE(success.count() + failure.count(), 1);
    QVERIFY2(failure.isEmpty(), failure.isEmpty() ? "" : qPrintable(failure.at(0).at(1).toString()));
    QProcess branch;
    branch.start("git", {"-C", destination, "rev-parse", "--abbrev-ref", "HEAD@{upstream}"});
    QVERIFY(branch.waitForFinished());
    QCOMPARE(branch.readAllStandardOutput().trimmed(), QByteArray("origin/main"));
}

void GitTest::cloneEmptyRepository()
{
    QTemporaryDir dir;
    QString repo = dir.filePath("repo");
    QCOMPARE(QProcess::execute("git", {"init", "--bare", repo}), 0);
    Git git;
    QSignalSpy failure(&git, &Git::cloneFailed);
    QSignalSpy success(&git, &Git::cloneSucceed);
    QVERIFY(git.cloneHttp(repo, dir.filePath("store")));
    QTRY_COMPARE(failure.count(), 1);
    QCOMPARE(success.count(), 0);
    QVERIFY(failure.at(0).at(1).toString().contains("empty"));
}

void GitTest::knownHosts()
{
    QTemporaryDir dir;
    QByteArray raw("test-host-key");
    QFile source(dir.filePath("known_hosts"));
    QVERIFY(source.open(QIODevice::WriteOnly));
    source.write("[example.com]:2222 ssh-rsa " + raw.toBase64() + "\n");
    source.close();
    Git git;
    QVERIFY(git.importKnownHosts(QUrl::fromLocalFile(source.fileName())));
    QCOMPARE(git.property("knownHosts").toString(), git.knownHostsPath());
    PayloadCB payload(false, SSHKey{"", "", "", git.knownHostsPath()});
    payload.port = 2222;
    git_remote_callbacks callbacks = GIT_REMOTE_CALLBACKS_INIT;
    VerificationJob::configureVerification(callbacks);
    git_cert_hostkey key = {};
    key.parent.cert_type = GIT_CERT_HOSTKEY_LIBSSH2;
    key.type = GIT_CERT_SSH_SHA1;
    QByteArray hash = QCryptographicHash::hash(raw, QCryptographicHash::Sha1);
    memcpy(key.hash_sha1, hash.constData(), 20);
    QCOMPARE(callbacks.certificate_check(&key.parent, 0, "example.com", &payload), 0);
    QCOMPARE(callbacks.certificate_check(&key.parent, 1, "wrong.example", &payload), int(GIT_ECERTIFICATE));
    payload.port = 22;
    QCOMPARE(callbacks.certificate_check(&key.parent, 1, "example.com", &payload), int(GIT_ECERTIFICATE));
    payload.port = 2222;
    key.hash_sha1[0] ^= 1;
    QCOMPARE(callbacks.certificate_check(&key.parent, 1, "example.com", &payload), int(GIT_ECERTIFICATE));
    QVERIFY(QFile::remove(git.knownHostsPath()));
}

void GitTest::pullDirty()
{
    QTemporaryDir dir;
    auto run = [&](const QStringList & args) {
        return QProcess::execute("git", QStringList{"-C", dir.path()} + args);
    };
    QCOMPARE(run({"init", "-b", "main"}), 0);
    QCOMPARE(run({"config", "user.name", "Test"}), 0);
    QCOMPARE(run({"config", "user.email", "test@example.com"}), 0);
    QCOMPARE(run({"commit", "--allow-empty", "-m", "initial"}), 0);
    QCOMPARE(run({"remote", "add", "origin", "ssh://git@localhost/repo"}), 0);
    QCOMPARE(run({"update-ref", "refs/remotes/origin/main", "HEAD"}), 0);
    QCOMPARE(run({"config", "branch.main.remote", "origin"}), 0);
    QCOMPARE(run({"config", "branch.main.merge", "refs/heads/main"}), 0);
    QFile local(dir.filePath("untracked"));
    QVERIFY(local.open(QIODevice::WriteOnly));
    local.write("local");
    local.close();
    Git git;
    QSignalSpy failure(&git, &Git::pullFailed);
    QVERIFY(git.pullSshKey(dir.path(), ""));
    QTRY_COMPARE(failure.count(), 1);
    QVERIFY(failure.at(0).at(1).toString().contains("local changes"));
    QVERIFY(local.open(QIODevice::ReadOnly));
    QCOMPARE(local.readAll(), QByteArray("local"));
}

// Anonymous fetch over real smart HTTP.
void GitTest::pullHttpFastForward()
{
    QTemporaryDir dir;
    QVERIFY(makeStoreBehindRemote(dir.path()));
    GitHttpServer server(dir.path());
    QVERIFY(server.listen());
    QVERIFY(setOrigin(dir.filePath("store"), server.url("remote.git")));

    Git git;
    const QString error = waitForPull(git, [&] { return git.pullHttp(dir.filePath("store")); });
    QVERIFY2(error.isEmpty(), qPrintable(error));
    QVERIFY(server.authorizedRequests > 0);
    QVERIFY(QFile::exists(dir.filePath("store/new.gpg")));
}

// The server demands Basic authentication: the first request is rejected with
// 401, libgit2 asks the app for credentials and retries with the password.
void GitTest::pullHttpPassFastForward()
{
    QTemporaryDir dir;
    QVERIFY(makeStoreBehindRemote(dir.path()));
    GitHttpServer server(dir.path(), "alice", "s3cret");
    QVERIFY(server.listen());
    QVERIFY(setOrigin(dir.filePath("store"), server.url("remote.git")));

    Git git;
    const QString error = waitForPull(git, [&] { return git.pullHttpPass(dir.filePath("store"), "s3cret"); });
    QVERIFY2(error.isEmpty(), qPrintable(error));
    QVERIFY(server.rejectedRequests > 0);
    QVERIFY(server.authorizedRequests > 0);
    QVERIFY(QFile::exists(dir.filePath("store/new.gpg")));
}

void GitTest::pullHttpPassWrongPassword()
{
    QTemporaryDir dir;
    QVERIFY(makeStoreBehindRemote(dir.path()));
    GitHttpServer server(dir.path(), "alice", "s3cret");
    QVERIFY(server.listen());
    QVERIFY(setOrigin(dir.filePath("store"), server.url("remote.git")));

    Git git;
    const QString error = waitForPull(git, [&] { return git.pullHttpPass(dir.filePath("store"), "wrong"); });
    QVERIFY2(error.contains("Authentication error"), qPrintable(error));
    QCOMPARE(server.authorizedRequests, 0);
    QVERIFY(!QFile::exists(dir.filePath("store/new.gpg")));
}

// Fetch through a real sshd with key authentication and a verified host key.
void GitTest::pullSshFastForward()
{
    if (SshServer::sshdPath().isEmpty())
        QSKIP("OpenSSH server (sshd) is not installed");
    QTemporaryDir dir;
    QVERIFY(makeStoreBehindRemote(dir.path()));
    const QString clientKey = dir.filePath("client_key");
    QVERIFY(SshServer::generateKey(clientKey));
    QFile clientPub(clientKey + ".pub");
    QVERIFY(clientPub.open(QIODevice::ReadOnly));
    SshServer server;
    QVERIFY2(server.start(dir.path(), clientPub.readAll()), qPrintable(server.error()));

    Git git;
    SshFilesGuard guard(git);
    QVERIFY(git.importSshKey(QUrl::fromLocalFile(clientKey), true));
    QVERIFY(git.importSshKey(QUrl::fromLocalFile(clientKey + ".pub"), false));
    QFile knownHosts(dir.filePath("known_hosts"));
    QVERIFY(knownHosts.open(QIODevice::WriteOnly));
    knownHosts.write(server.knownHostsLine(dir.filePath("host_key.pub")));
    knownHosts.close();
    QVERIFY(git.importKnownHosts(QUrl::fromLocalFile(knownHosts.fileName())));
    QVERIFY(setOrigin(dir.filePath("store"), server.url(dir.filePath("remote.git"))));

    const QString error = waitForPull(git, [&] { return git.pullSshKey(dir.filePath("store"), ""); });
    QVERIFY2(error.isEmpty(), qPrintable(error + "\nsshd log:\n" + server.log()));
    QVERIFY(QFile::exists(dir.filePath("store/new.gpg")));
}

// The server's real host key is not in known_hosts (another key is), so the
// connection must be refused before anything is fetched.
void GitTest::pullSshUnknownHostKey()
{
    if (SshServer::sshdPath().isEmpty())
        QSKIP("OpenSSH server (sshd) is not installed");
    QTemporaryDir dir;
    QVERIFY(makeStoreBehindRemote(dir.path()));
    const QString clientKey = dir.filePath("client_key");
    QVERIFY(SshServer::generateKey(clientKey));
    QFile clientPub(clientKey + ".pub");
    QVERIFY(clientPub.open(QIODevice::ReadOnly));
    SshServer server;
    QVERIFY2(server.start(dir.path(), clientPub.readAll()), qPrintable(server.error()));
    QVERIFY(SshServer::generateKey(dir.filePath("other_host_key")));

    Git git;
    SshFilesGuard guard(git);
    QVERIFY(git.importSshKey(QUrl::fromLocalFile(clientKey), true));
    QVERIFY(git.importSshKey(QUrl::fromLocalFile(clientKey + ".pub"), false));
    QFile knownHosts(dir.filePath("known_hosts"));
    QVERIFY(knownHosts.open(QIODevice::WriteOnly));
    knownHosts.write(server.knownHostsLine(dir.filePath("other_host_key.pub")));
    knownHosts.close();
    QVERIFY(git.importKnownHosts(QUrl::fromLocalFile(knownHosts.fileName())));
    QVERIFY(setOrigin(dir.filePath("store"), server.url(dir.filePath("remote.git"))));

    const QString error = waitForPull(git, [&] { return git.pullSshKey(dir.filePath("store"), ""); });
    QVERIFY(!error.isEmpty());
    QVERIFY(!QFile::exists(dir.filePath("store/new.gpg")));
}

void GitTest::pullCredentialsMismatch()
{
    QTemporaryDir dir;
    auto run = [&](const QStringList & args) {
        return QProcess::execute("git", QStringList{"-C", dir.path()} + args);
    };
    QCOMPARE(run({"init", "-b", "main"}), 0);
    QCOMPARE(run({"config", "user.name", "Test"}), 0);
    QCOMPARE(run({"config", "user.email", "test@example.com"}), 0);
    QCOMPARE(run({"commit", "--allow-empty", "-m", "initial"}), 0);
    QCOMPARE(run({"remote", "add", "origin", "ssh://git@localhost/repo"}), 0);
    QCOMPARE(run({"update-ref", "refs/remotes/origin/main", "HEAD"}), 0);
    QCOMPARE(run({"config", "branch.main.remote", "origin"}), 0);
    QCOMPARE(run({"config", "branch.main.merge", "refs/heads/main"}), 0);
    Git git;
    QSignalSpy failure(&git, &Git::pullFailed);
    QVERIFY(git.pullHttpPass(dir.path(), "secret"));
    QTRY_COMPARE(failure.count(), 1);
    QVERIFY(failure.at(0).at(1).toString().contains("authentication method"));
}

QTEST_MAIN(GitTest)
#include "tst_git.moc"