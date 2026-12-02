#include "pulljob.h"
#include <QUrl>

PullJob::PullJob(QString path, cred_type cred) : GitJob(cred), m_path(path) {}

void PullJob::run()
{
    git_repository *rawRepo = nullptr;
    git_reference *rawHead = nullptr, *rawUpstream = nullptr;
    git_remote *rawRemote = nullptr;
    git_annotated_commit *rawTarget = nullptr;
    git_commit *rawCommit = nullptr;
    git_status_list *rawStatus = nullptr;
    int ret = 0;
    QString message;
    PayloadCB payload(false, m_cred);
    auto fail = [&](const QString &text) { ret = -1; message = text; };

    do {
        if ((ret = git_repository_open(&rawRepo, m_path.toUtf8().constData())) < 0) break;
        if (git_repository_state(rawRepo) != GIT_REPOSITORY_STATE_NONE) {
            fail("Repository has an operation in progress"); break;
        }
        if ((ret = git_repository_head(&rawHead, rawRepo)) < 0) break;
        if (!git_reference_is_branch(rawHead)) { fail("HEAD is detached"); break; }
        if ((ret = git_branch_upstream(&rawUpstream, rawHead)) < 0) break;
        git_buf remoteName = {};
        ret = git_branch_upstream_remote(&remoteName, rawRepo, git_reference_name(rawHead));
        QString remote = QString::fromUtf8(remoteName.ptr ? remoteName.ptr : "");
        git_buf_dispose(&remoteName);
        if (ret < 0) break;
        if ((ret = git_remote_lookup(&rawRemote, rawRepo, remote.toUtf8().constData())) < 0) break;
        QString url = QString::fromUtf8(git_remote_url(rawRemote));
        if (url.startsWith("ssh://", Qt::CaseInsensitive)) payload.port = QUrl(url).port(22);
        if (!(url.startsWith("ssh://", Qt::CaseInsensitive) ||
              (!url.contains("://") && url.contains('@') && url.contains(':')))) {
            fail("Upstream remote is not an SSH URL"); break;
        }
        git_status_options statusOptions = GIT_STATUS_OPTIONS_INIT;
        statusOptions.show = GIT_STATUS_SHOW_INDEX_AND_WORKDIR;
        statusOptions.flags = GIT_STATUS_OPT_INCLUDE_UNTRACKED | GIT_STATUS_OPT_RECURSE_UNTRACKED_DIRS;
        if ((ret = git_status_list_new(&rawStatus, rawRepo, &statusOptions)) < 0) break;
        if (git_status_list_entrycount(rawStatus)) { fail("Working tree or index has local changes"); break; }
        git_fetch_options fetch = GIT_FETCH_OPTIONS_INIT;
        fetch.callbacks.credentials = credentialsCB;
        fetch.callbacks.payload = &payload;
        configureVerification(fetch.callbacks);
        if ((ret = git_remote_fetch(rawRemote, nullptr, &fetch, nullptr)) < 0) break;
        git_reference_free(rawUpstream); rawUpstream = nullptr;
        if ((ret = git_branch_upstream(&rawUpstream, rawHead)) < 0) break;
        if ((ret = git_annotated_commit_from_ref(&rawTarget, rawRepo, rawUpstream)) < 0) break;
        git_merge_analysis_t analysis;
        git_merge_preference_t preference;
        const git_annotated_commit *targets[] = {rawTarget};
        if ((ret = git_merge_analysis(&analysis, &preference, rawRepo, targets, 1)) < 0) break;
        if (analysis & GIT_MERGE_ANALYSIS_UP_TO_DATE) break;
        if (!(analysis & GIT_MERGE_ANALYSIS_FASTFORWARD)) { fail("Pull is not a fast-forward"); break; }
        if ((ret = git_commit_lookup(&rawCommit, rawRepo, git_annotated_commit_id(rawTarget))) < 0) break;
        git_checkout_options checkout = GIT_CHECKOUT_OPTIONS_INIT;
        checkout.checkout_strategy = GIT_CHECKOUT_SAFE;
        if ((ret = git_checkout_tree(rawRepo, reinterpret_cast<git_object *>(rawCommit), &checkout)) < 0) break;
        git_reference *updated = nullptr;
        ret = git_reference_create_matching(&updated, rawRepo, git_reference_name(rawHead),
                                             git_commit_id(rawCommit), 1, git_reference_target(rawHead), "pull: fast-forward");
        git_reference_free(updated);
        if (ret < 0) {
            const git_error *error = git_error_last();
            message = error && error->message ? QString::fromUtf8(error->message) : "Failed to update branch";
            git_commit *original = nullptr;
            int rollback = git_commit_lookup(&original, rawRepo, git_reference_target(rawHead));
            if (!rollback) rollback = git_checkout_tree(rawRepo, reinterpret_cast<git_object *>(original), &checkout);
            git_commit_free(original);
            if (rollback < 0) message += "; failed to restore working tree, manual recovery required";
        }
    } while (false);
    if (ret < 0 && message.isEmpty()) {
        const git_error *error = git_error_last();
        message = error && error->message ? QString::fromUtf8(error->message) : "Pull failed";
    }
    git_status_list_free(rawStatus);
    git_commit_free(rawCommit);
    git_annotated_commit_free(rawTarget);
    git_remote_free(rawRemote);
    git_reference_free(rawUpstream);
    git_reference_free(rawHead);
    git_repository_free(rawRepo);
    emit resultReady(ret, message);
}