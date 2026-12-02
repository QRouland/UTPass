#include <QtTest>
#include <QTemporaryDir>
#include <QSignalSpy>
#include <QProcess>
#include <QStandardPaths>
#include <QCryptographicHash>
#include <sys/stat.h>
#include "../../plugins/Git/git.h"

class VerificationJob : public GitJob {
public:
    VerificationJob() : GitJob(HTTP{}) {}
    using GitJob::configureVerification;
};

// Creates a bare repository whose HEAD points to "master" and pushes a
// commit with a password file to the given branch only.
static bool makeBareRepo(const QString &repo, const QString &work, const QString &branch)
{
    auto git = [](const QStringList &args) { return QProcess::execute("git", args) == 0; };
    return git({"init", "--bare", repo}) &&
           git({"-C", repo, "symbolic-ref", "HEAD", "refs/heads/master"}) &&
           git({"init", work}) &&
           git({"-C", work, "checkout", "-b", branch}) &&
           QFile(work + "/site.gpg").open(QIODevice::WriteOnly) &&
           git({"-C", work, "add", "site.gpg"}) &&
           git({"-C", work, "-c", "user.name=Test", "-c", "user.email=test@example.com", "commit", "-m", "initial"}) &&
           git({"-C", work, "push", repo, branch});
}

class GitTest : public QObject
{
    Q_OBJECT
private slots:
    void initTestCase() { QStandardPaths::setTestModeEnabled(true); }
    void keys();
    void pullFailure();
    void pullDirty();
    void cloneDestination();
    void cloneUnbornRemoteHead();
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
    auto run = [&](const QStringList &args) {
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

QTEST_MAIN(GitTest)
#include "tst_git.moc"