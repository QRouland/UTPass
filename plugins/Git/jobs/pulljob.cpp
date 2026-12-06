#include "pulljob.h"
#include <QUrl>

namespace {

bool isSshUrl(const QString &url)
{
    // ssh://host/path, or the scp-like form user@host:path
    return url.startsWith("ssh://", Qt::CaseInsensitive) ||
           (!url.contains("://") && url.contains('@') && url.contains(':'));
}

bool isHttpUrl(const QString &url)
{
    return url.startsWith("http://", Qt::CaseInsensitive) || url.startsWith("https://", Qt::CaseInsensitive);
}

/**
 * Check that the remote URL can be used with the selected authentication
 * method, so the user gets a clear message instead of a libgit2 error.
 */
bool urlMatchesCredentials(const QString &url, const cred_type &cred)
{
    if (std::holds_alternative<SSHKey>(cred))
        return isSshUrl(url);
    if (std::holds_alternative<HTTPUserPass>(cred))
        return isHttpUrl(url);
    return !isSshUrl(url); // HTTP: any transport that does not need credentials
}

QString credentialsErrorMessage(ErrorCodeCB err)
{
    switch (err) {
    case ErrorCodeCB::NoUsername:
        return "Username is missing in the remote URL";
    case ErrorCodeCB::InvalidCreds:
        return "Authentication error, credentials may be invalid";
    case ErrorCodeCB::UrlTypeDoNotMatchCreds:
        return "Credentials type does not match the remote URL";
    default:
        return QString();
    }
}

/**
 * Owns the libgit2 objects used during a pull. The destructor frees them, so a
 * step can simply return false when it fails.
 */
struct PullContext {
    git_repository *repo = nullptr;
    git_reference *head = nullptr;      ///< the current local branch
    git_reference *upstream = nullptr;  ///< its remote-tracking branch, e.g. origin/main
    git_remote *remote = nullptr;
    git_annotated_commit *target = nullptr;
    git_commit *commit = nullptr;       ///< the commit to fast-forward to
    QString error;                      ///< set by the step that failed

    PullContext() = default;
    PullContext(const PullContext &) = delete;            // owns raw pointers: forbid copies
    PullContext &operator=(const PullContext &) = delete;
    ~PullContext()
    {
        git_commit_free(commit);
        git_annotated_commit_free(target);
        git_remote_free(remote);
        git_reference_free(upstream);
        git_reference_free(head);
        git_repository_free(repo);
    }
};

/** Record message as the error and return false, so steps can write `return fail(ctx, "...")`. */
bool fail(PullContext &ctx, const QString &message)
{
    ctx.error = message;
    return false;
}

/** Record the last libgit2 error (or fallback) and return false. */
bool failGit(PullContext &ctx, const QString &fallback)
{
    return fail(ctx, lastGitError(fallback));
}

int checkoutCommit(git_repository *repo, git_commit *commit)
{
    git_checkout_options checkout = GIT_CHECKOUT_OPTIONS_INIT;
    checkout.checkout_strategy = GIT_CHECKOUT_SAFE;
    return git_checkout_tree(repo, reinterpret_cast<git_object *>(commit), &checkout);
}

/**
 * Open the repository and check that no operation (merge, rebase, ...) is in
 * progress and that HEAD is a branch.
 */
bool openAndValidateRepository(PullContext &ctx, const QString &path)
{
    if (git_repository_open(&ctx.repo, path.toUtf8().constData()) < 0)
        return failGit(ctx, "Failed to open repository");
    if (git_repository_state(ctx.repo) != GIT_REPOSITORY_STATE_NONE)
        return fail(ctx, "Repository has an operation in progress");
    if (git_repository_head(&ctx.head, ctx.repo) < 0)
        return failGit(ctx, "Failed to read HEAD");
    if (!git_reference_is_branch(ctx.head))
        return fail(ctx, "HEAD is detached");
    return true;
}

/**
 * Find the remote the current branch tracks and check that its URL fits the
 * credentials. Also sets the SSH port in payload for host key verification.
 */
bool getUpstreamRemote(PullContext &ctx, const cred_type &cred, PayloadCB &payload)
{
    if (git_branch_upstream(&ctx.upstream, ctx.head) < 0)
        return failGit(ctx, "The current branch has no upstream");
    git_buf remoteName = {};
    int ret = git_branch_upstream_remote(&remoteName, ctx.repo, git_reference_name(ctx.head));
    const QString remote = QString::fromUtf8(remoteName.ptr ? remoteName.ptr : "");
    git_buf_dispose(&remoteName);
    if (ret < 0)
        return failGit(ctx, "Failed to find the upstream remote");
    if (git_remote_lookup(&ctx.remote, ctx.repo, remote.toUtf8().constData()) < 0)
        return failGit(ctx, "Failed to look up remote " + remote);

    const QString url = QString::fromUtf8(git_remote_url(ctx.remote));
    if (url.startsWith("ssh://", Qt::CaseInsensitive))
        payload.port = QUrl(url).port(22);
    if (!urlMatchesCredentials(url, cred))
        return fail(ctx, "Upstream remote URL does not match the repository's authentication method");
    return true;
}

/**
 * Refuse to pull when there are staged, modified or untracked files, so a
 * checkout can never overwrite local changes.
 */
bool checkWorkingTreeClean(PullContext &ctx)
{
    git_status_options options = GIT_STATUS_OPTIONS_INIT;
    options.show = GIT_STATUS_SHOW_INDEX_AND_WORKDIR;
    options.flags = GIT_STATUS_OPT_INCLUDE_UNTRACKED | GIT_STATUS_OPT_RECURSE_UNTRACKED_DIRS;
    git_status_list *status = nullptr;
    if (git_status_list_new(&status, ctx.repo, &options) < 0)
        return failGit(ctx, "Failed to read repository status");
    const size_t changes = git_status_list_entrycount(status);
    git_status_list_free(status);
    if (changes)
        return fail(ctx, "Working tree or index has local changes");
    return true;
}

/**
 * Fetch from the upstream remote. callbacks provide the credentials and host
 * verification; their payload must be payload.
 */
bool fetchRemote(PullContext &ctx, const git_remote_callbacks &callbacks, const PayloadCB &payload)
{
    git_fetch_options fetch = GIT_FETCH_OPTIONS_INIT;
    fetch.callbacks = callbacks;
    int ret = git_remote_fetch(ctx.remote, nullptr, &fetch, nullptr);
    if (ret == GIT_EUSER) {
        QString message = credentialsErrorMessage(payload.err);
        if (!message.isEmpty())
            return fail(ctx, message);
    }
    if (ret < 0)
        return failGit(ctx, "Fetch failed");
    return true;
}

/** Re-read the remote-tracking branch, which the fetch may have moved. */
bool getUpstreamTarget(PullContext &ctx)
{
    git_reference_free(ctx.upstream);
    ctx.upstream = nullptr;
    if (git_branch_upstream(&ctx.upstream, ctx.head) < 0)
        return failGit(ctx, "The current branch has no upstream");
    if (git_annotated_commit_from_ref(&ctx.target, ctx.repo, ctx.upstream) < 0)
        return failGit(ctx, "Failed to read the upstream commit");
    return true;
}

/**
 * Check that the upstream commit can be reached by fast-forwarding and check
 * it out. Sets upToDate (and checks out nothing) when there is nothing to pull.
 */
bool performFastForward(PullContext &ctx, bool &upToDate)
{
    git_merge_analysis_t analysis;
    git_merge_preference_t preference;
    const git_annotated_commit *targets[] = {ctx.target};
    if (git_merge_analysis(&analysis, &preference, ctx.repo, targets, 1) < 0)
        return failGit(ctx, "Failed to analyse the changes to pull");
    upToDate = analysis & GIT_MERGE_ANALYSIS_UP_TO_DATE;
    if (upToDate)
        return true;
    if (!(analysis & GIT_MERGE_ANALYSIS_FASTFORWARD))
        return fail(ctx, "Pull is not a fast-forward");
    if (git_commit_lookup(&ctx.commit, ctx.repo, git_annotated_commit_id(ctx.target)) < 0)
        return failGit(ctx, "Failed to look up the upstream commit");
    if (checkoutCommit(ctx.repo, ctx.commit) < 0)
        return failGit(ctx, "Failed to check out the upstream commit");
    return true;
}

/**
 * Move the local branch to the checked-out commit. If that fails, check the
 * original commit out again so the working tree matches the branch.
 */
bool updateBranchReference(PullContext &ctx)
{
    git_reference *updated = nullptr;
    int ret = git_reference_create_matching(&updated, ctx.repo, git_reference_name(ctx.head),
                                            git_commit_id(ctx.commit), 1, git_reference_target(ctx.head),
                                            "pull: fast-forward");
    git_reference_free(updated);
    if (ret == 0)
        return true;

    QString message = lastGitError("Failed to update branch");
    git_commit *original = nullptr;
    int rollback = git_commit_lookup(&original, ctx.repo, git_reference_target(ctx.head));
    if (rollback == 0)
        rollback = checkoutCommit(ctx.repo, original);
    git_commit_free(original);
    if (rollback < 0)
        message += "; failed to restore working tree, manual recovery required";
    return fail(ctx, message);
}

} // namespace

PullJob::PullJob(QString path, cred_type cred) : GitJob(cred), m_path(path) {}

void PullJob::run()
{
    PullContext ctx;
    PayloadCB payload(false, m_cred);
    git_remote_callbacks callbacks = GIT_REMOTE_CALLBACKS_INIT;
    callbacks.credentials = credentialsCB;
    callbacks.payload = &payload;
    configureVerification(callbacks);
    bool upToDate = false;

    // Each step returns false and sets ctx.error when it fails; && stops at the first failure.
    const bool ok = openAndValidateRepository(ctx, m_path)
                    && getUpstreamRemote(ctx, m_cred, payload)
                    && checkWorkingTreeClean(ctx)
                    && fetchRemote(ctx, callbacks, payload)
                    && getUpstreamTarget(ctx)
                    && performFastForward(ctx, upToDate)
                    && (upToDate || updateBranchReference(ctx));

    emit resultReady(ok ? 0 : -1, ok ? QString() : ctx.error);
}
