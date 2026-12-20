#include <QStandardPaths>
#include <QDir>
#include <QUrl>
#include <QDebug>
#include <QObject>
#include <QStringList>
#include <QTemporaryDir>
#include <QUuid>
#include <memory>
#include <type_traits>
extern "C" {
#include <git2.h>
}

#include "clonejob.h"
#include "../error.h"

namespace {
/**
 * Collect the names of the remote-tracking branches under remotePrefix
 * (e.g. "origin/main" -> "main"), skipping the symbolic "<remote>/HEAD".
 * Returns false if the branches could not be listed; the libgit2 error is
 * then available through lastGitError().
 */
bool getRemoteBranches(git_repository *repo, const QString &remotePrefix, QStringList &branches)
{
    git_branch_iterator *it = nullptr;
    if (git_branch_iterator_new(&it, repo, GIT_BRANCH_REMOTE) < 0)
        return false;
    git_reference *ref = nullptr;
    git_branch_t type;
    while (git_branch_next(&ref, &type, it) == 0) {
        const char *name = nullptr;
        if (git_branch_name(&name, ref) == 0 && name) {
            QString branch = QString::fromUtf8(name);
            if (branch.startsWith(remotePrefix) && branch != remotePrefix + "HEAD")
                branches << branch.mid(remotePrefix.size());
        }
        git_reference_free(ref);
    }
    git_branch_iterator_free(it);
    return true;
}

/**
 * Pick the branch to check out: the branch remote HEAD points to, then main, then
 * master, then the only branch if there is exactly one. Returns an empty string
 * if no choice can be made.
 */
QString determineDefaultBranch(git_repository *repo, const QStringList &remoteBranches)
{
    QStringList candidates;
    git_reference *head = nullptr;
    if (git_reference_lookup(&head, repo, "HEAD") == 0) {
        const QString target = QString::fromUtf8(git_reference_symbolic_target(head));
        const QString prefix = "refs/heads/";
        if (target.startsWith(prefix)) {
            candidates << target.mid(prefix.size());
        }
        git_reference_free(head);
    }
    candidates << "main" << "master";

    for (const QString &candidate : candidates) {
        if (remoteBranches.contains(candidate))
            return candidate;
    }
    return remoteBranches.size() == 1 ? remoteBranches.first() : QString();
}

/**
 * Create a local branch named branch that points to the same commit as
 * remotePrefix + branch (e.g. "origin/main") and set that remote branch as its
 * upstream. On success, local and commit are set; the caller must free them.
 * Returns a libgit2 error code (0 on success).
 */
int createLocalTrackingBranch(git_repository *repo, const QString &remotePrefix, const QString &branch,
                              git_reference **local, git_commit **commit)
{
    const QByteArray localName = branch.toUtf8();
    const QByteArray upstreamName = (remotePrefix + branch).toUtf8();
    git_reference *upstream = nullptr;
    int ret = git_branch_lookup(&upstream, repo, upstreamName.constData(), GIT_BRANCH_REMOTE);
    if (ret == 0)
        ret = git_commit_lookup(commit, repo, git_reference_target(upstream));
    if (ret == 0)
        ret = git_branch_create(local, repo, localName.constData(), *commit, 0);
    if (ret == 0)
        ret = git_branch_set_upstream(*local, upstreamName.constData());
    git_reference_free(upstream);
    return ret;
}

/**
 * Update the working tree and index to match commit. GIT_CHECKOUT_SAFE never
 * overwrites local modifications. Returns a libgit2 error code (0 on success).
 */
int checkoutBranchCommit(git_repository *repo, git_commit *commit)
{
    git_checkout_options checkout = GIT_CHECKOUT_OPTIONS_INIT;
    checkout.checkout_strategy = GIT_CHECKOUT_SAFE;
    return git_checkout_tree(repo, reinterpret_cast<git_object *>(commit), &checkout);
}

/**
 * Point HEAD at the given local branch. Returns a libgit2 error code (0 on success).
 */
int setRepositoryHead(git_repository *repo, git_reference *local)
{
    return git_repository_set_head(repo, git_reference_name(local));
}

/**
 * git_clone() succeeds without checking anything out when the remote HEAD
 * points to a branch that does not exist (e.g. a bare repository whose HEAD is
 * refs/heads/master while only "main" was pushed). Pick the branch to use,
 * create a local tracking branch for it and check it out.
 */
QPair<GitCloneErrorCode, QString> checkoutUnbornHead(git_repository *repo)
{
    const QString remotePrefix = "origin/";
    QStringList remoteBranches;
    if (!getRemoteBranches(repo, remotePrefix, remoteBranches))
        return {GitCloneErrorCode::UnexpectedError, lastGitError("Failed to list remote branches")};

    if (remoteBranches.isEmpty())
        return {GitCloneErrorCode::UnexpectedError, "The remote repository is empty (it has no branches)"};

    QString branch = determineDefaultBranch(repo, remoteBranches);
    if (branch.isEmpty())
        return {GitCloneErrorCode::UnexpectedError,
                "The remote HEAD points to a missing branch; cannot choose between: " + remoteBranches.join(", ")};

    qDebug() << "[CloneJob] Remote HEAD is unborn, checking out branch" << branch;

    git_reference *local = nullptr;
    git_commit *commit = nullptr;
    int ret = createLocalTrackingBranch(repo, remotePrefix, branch, &local, &commit);
    if (ret == 0)
        ret = checkoutBranchCommit(repo, commit);
    if (ret == 0)
        ret = setRepositoryHead(repo, local);
    QString message = ret < 0 ? lastGitError("Failed to check out branch " + branch) : QString();
    git_reference_free(local);
    git_commit_free(commit);
    if (ret < 0)
        return {GitCloneErrorCode::UnexpectedError, message};
    return {GitCloneErrorCode::Successful, "success"};
}

} // namespace

CloneJob::CloneJob(QString url, QString path, cred_type cred):
    GitJob(cred),
    m_url(url),
    m_path(path)
{
    this->setObjectName("CloneJob");
}

void CloneJob::run()
{
    QDir cache = QFileInfo(m_path).absoluteDir();
    if (!cache.mkpath(".")) {
        emit resultReady(code_err(GitCloneErrorCode::UnexpectedError), "Failed to create clone cache directory");
        return;
    }
    QTemporaryDir temporary(cache.filePath("clone-XXXXXX"));
    if (!temporary.isValid()) {
        emit resultReady(code_err(GitCloneErrorCode::UnexpectedError), "Failed to create temporary clone directory");
        return;
    }
    QDir tmp_dir(temporary.path());
    auto [errorCode, errorMessage] = this->clone(m_url, tmp_dir.absolutePath(), this->m_cred, this->credentialsCB);

    if (errorCode == GitCloneErrorCode::Successful) {
        if (!this->moveToDestination(tmp_dir, this->m_path)) {
            errorCode = GitCloneErrorCode::UnexpectedError;
            errorMessage = "Failed to move clone to destination";
        }
    }

    emit resultReady(code_err(errorCode), errorMessage);
}

bool CloneJob::moveToDestination(QDir tmp_dir, const QString& path)
{
    QDir destination_dir(path);
    const QString destination = destination_dir.absolutePath();
    const QString backup = destination + ".backup-" + QUuid::createUuid().toString(QUuid::WithoutBraces);
    bool hadDestination = QFileInfo::exists(destination) || QFileInfo(destination).isSymLink();
    if (hadDestination && !QDir().rename(destination, backup)) return false;

    qDebug() << "[CloneJob] Moving cloned content to destination dir";

    if (!QDir().rename(tmp_dir.absolutePath(), destination_dir.absolutePath())) {
        qWarning() << "[CloneJob] Failed to move directory from" << tmp_dir.absolutePath() << "to" <<
                   destination_dir.absolutePath();
        if (hadDestination && !QDir().rename(backup, destination))
            qWarning() << "[CloneJob] Original destination preserved at" << backup;
        return false;
    }

    if (hadDestination) {
        QFileInfo info(backup);
        bool removed = info.isDir() && !info.isSymLink() ? QDir(backup).removeRecursively() : QFile::remove(backup);
        if (!removed) qWarning() << "[CloneJob] Original destination retained at" << backup;
    }

    return true;
}

const QPair<GitCloneErrorCode, QString> CloneJob::clone(QString url, QString path, cred_type cred,
        git_cred_acquire_cb cb)
{
    git_repository *repo = nullptr;  // Use nullptr for type safety
    git_clone_options opts = GIT_CLONE_OPTIONS_INIT;
    PayloadCB payload(false, cred);

    if (url.startsWith("ssh://", Qt::CaseInsensitive))
        payload.port = QUrl(url).port(22);

    opts.fetch_opts.callbacks.credentials = cb;
    opts.fetch_opts.callbacks.payload = &payload;
    configureVerification(opts.fetch_opts.callbacks);

    int ret = git_clone(&repo, url.toLocal8Bit().data(), path.toLocal8Bit().data(), &opts);

    // Map the application specific cb errors if any
    if (ret == GIT_EUSER) {
        if (payload.err == ErrorCodeCB::NoUsername)
            return {GitCloneErrorCode::NoUsername, "no username provided in URL"};
        if (payload.err == ErrorCodeCB::InvalidCreds)
            return {GitCloneErrorCode::AuthentificationError, "authentification error"};
        if (payload.err == ErrorCodeCB::UrlTypeDoNotMatchCreds)
            return {GitCloneErrorCode::UrlTypeDoNotMatchCreds, "invalid creds types for provided url"};
        return {GitCloneErrorCode::UnexpectedError, "unexcepted error occured"};
    }

    const git_error* err = git_error_last();  // Retrieve the last error git error

    // Log error details for debugging
    if (err) {
        qDebug() << "[CloneJob] Error class:" << err->klass;
        qDebug() << "[CloneJob] Error message:" << err->message;
    }

    if (ret == 0) {
        QPair<GitCloneErrorCode, QString> result = {GitCloneErrorCode::Successful, "success"};
        if (git_repository_head_unborn(repo) == 1)
            result = checkoutUnbornHead(repo);
        git_repository_free(repo);
        return result;
    }

    if (repo) {
        git_repository_free(repo);
    }

    // Return the error code mapped from git_error_last
    auto code = gitErrorToGitCloneErrorCode(err);
    return {code == GitCloneErrorCode::Successful ? GitCloneErrorCode::UnexpectedError : code,
            err && err->message ? QString::fromUtf8(err->message) : "clone failed"};
}
