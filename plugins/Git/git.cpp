#include "error.h"
#include <QUrl>
#include <QtCore/QDir>
#include <QDebug>
#include <QStandardPaths>
#include <QSaveFile>
#include <fcntl.h>
#include <unistd.h>
extern "C" {
#include <git2.h>
}

#include "git.h"
#include "utils.h"
#include "jobs/clonejob.h"
#include "jobs/gitjob.h"
#include "jobs/pulljob.h"

namespace {

/**
 * Copy an already opened private key file to destinationPath without ever
 * making its contents readable by others: the file is created with mode 0600,
 * O_EXCL refuses to overwrite an existing file and O_NOFOLLOW refuses to
 * follow a symlink planted at the destination. A partially written file is
 * removed on failure.
 */
bool copyPrivateKeySecurely(QFile &source, const QString &destinationPath)
{
    const QByteArray path = QFile::encodeName(destinationPath);
    int fd = ::open(path.constData(), O_WRONLY | O_CREAT | O_EXCL | O_NOFOLLOW, 0600);
    if (fd < 0)
        return false;
    QFile destination;
    if (!destination.open(fd, QIODevice::WriteOnly, QFileDevice::AutoCloseHandle)) {
        ::close(fd);
        QFile::remove(destinationPath);
        return false;
    }
    bool ok = true;
    while (!source.atEnd()) {
        QByteArray data = source.read(16384);
        if (data.isEmpty() || destination.write(data) != data.size()) {
            ok = false;
            break;
        }
    }
    ok = destination.flush() && ok && source.error() == QFileDevice::NoError;
    destination.close();
    if (!ok)
        QFile::remove(destinationPath);
    return ok;
}

} // namespace

Git::Git():
    m_sem(std::unique_ptr<QSemaphore>(new QSemaphore(1))),
    m_ssh_homedir (QStandardPaths::writableLocation(
                       QStandardPaths::AppDataLocation).append("/.ssh"))
{
    qDebug() << "[Git] SSH Home is " << m_ssh_homedir.absolutePath();
    QDir m_ssh_homedir(this->m_ssh_homedir);
    if (!m_ssh_homedir.exists()) {
        m_ssh_homedir.mkpath(".");
    }
    git_libgit2_init();
}

Git::~Git()
{
    git_libgit2_shutdown();
}


bool Git::clone(QString url, QString path, cred_type mode)
{
    if (!this->m_sem->tryAcquire(1, 500)) {
        qWarning() << "[Git] Can acquire git semaphore a command is already running ";
        return false;
    }
    auto v =  overload {
        [](const HTTP & x)        { UNUSED(x); return "HTTP"; },
        [](const HTTPUserPass & x)    { UNUSED(x); return "HTTPAuth"; },
        [](const SSHKey & x)      { UNUSED(x); return "SSHKey"; },
    };
    qDebug() << "[Git] Creating clone Job  " << url << " " << path << " " << std::visit(v, mode);
    CloneJob *clone_job = new CloneJob(url, path, mode);
    connect(clone_job, &CloneJob::resultReady, this, &Git::cloneResult);
    connect(clone_job, &CloneJob::finished, clone_job, &QObject::deleteLater);
    clone_job->start();
    return true;
}

bool Git::cloneHttp(QString url, QString path)
{
    qInfo() << "[Git] Call clone command Http " << url << " " << path;
    HTTP mode = {};
    return this->clone(url, path, mode);
}

bool Git::cloneHttpPass(QString url, QString path, QString pass)
{
    qInfo() << "[Git] Call clone command HttpPass " << url << " " << path;
    HTTPUserPass mode = { pass };
    return this->clone(url, path, mode);
}

bool Git::cloneSshKey(QString url, QString path, QString passphrase)
{
    qInfo() << "[Git] Call clone command SshKey " << url << " " << path;

    SSHKey mode = { this->pubKeyPath(), this->privKeyPath(), passphrase, knownHostsPath() };
    return this->clone(url, path, mode);
}

void Git::cloneResult(const int err_code, const QString message)
{
    this->m_sem->release();
    if (err_code == code_err(GitCloneErrorCode::Successful)) {
        emit cloneSucceed();
    } else {
        emit cloneFailed(err_code, message);
    }
}

bool Git::pull(QString repoPath, cred_type mode)
{
    if (!m_sem->tryAcquire(1, 500)) {
        qWarning() << "[Git] Can acquire git semaphore a command is already running ";
        return false;
    }
    auto *job = new PullJob(repoPath, mode);
    connect(job, &PullJob::resultReady, this, &Git::pullResult);
    connect(job, &PullJob::finished, job, &QObject::deleteLater);
    job->start();
    return true;
}

bool Git::pullHttp(QString repoPath)
{
    qInfo() << "[Git] Call pull command Http " << repoPath;
    return pull(repoPath, HTTP{});
}

bool Git::pullHttpPass(QString repoPath, QString pass)
{
    qInfo() << "[Git] Call pull command HttpPass " << repoPath;
    return pull(repoPath, HTTPUserPass{pass});
}

bool Git::pullSshKey(QString repoPath, QString passphrase)
{
    qInfo() << "[Git] Call pull command SshKey " << repoPath;
    return pull(repoPath, SSHKey{pubKeyPath(), privKeyPath(), passphrase, knownHostsPath()});
}

void Git::pullResult(int err_code, QString message)
{
    m_sem->release();
    if (err_code == 0)
        emit pullSucceed();
    else
        emit pullFailed(err_code, message);
}

bool Git::importKnownHosts(QUrl sourcePath)
{
    if (!sourcePath.isLocalFile()) return false;
    QFile source(sourcePath.toLocalFile());
    if (!source.open(QIODevice::ReadOnly)) return false;
    QSaveFile destination(knownHostsPath());
    if (!destination.open(QIODevice::WriteOnly)) return false;
    while (!source.atEnd()) {
        QByteArray data = source.read(16384);
        if (data.isEmpty() || destination.write(data) != data.size()) return false;
    }
    return source.error() == QFileDevice::NoError && destination.commit();
}

bool Git::importSshKey(QUrl source_path, bool is_private)
{
    auto destination_path = is_private ? this->privKeyPath() : this->pubKeyPath();

    QFile source_file(source_path.toLocalFile());

    if (!source_file.exists()) {
        qWarning() << "[Git] Source file does not exist.";
        return false;
    }

    QDir target_dir = QFileInfo(destination_path).absoluteDir();
    if (!target_dir.exists()) {
        if (!target_dir.mkpath(".")) {
            qWarning() << "[Git] Failed to create target directory.";
            return false;
        }
    }
    if (!is_private)
        return source_file.copy(destination_path);
    if (!source_file.open(QIODevice::ReadOnly))
        return false;
    return copyPrivateKeySecurely(source_file, destination_path);
}
