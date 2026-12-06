#include <QDebug>
#include <QCryptographicHash>
#include <libssh2.h>
#include <cstring>

#include "gitjob.h"
#include "../utils.h"

extern "C" {
#include <git2.h>
}

QString lastGitError(const QString &fallback)
{
    const git_error *err = git_error_last();
    return err && err->message ? QString::fromUtf8(err->message) : fallback;
}

namespace {

/**
 * An SSH host key can only be verified when the repository uses SSH key
 * credentials (which carry the known_hosts path), the host name is known and
 * libgit2 provides the key's SHA-1 fingerprint.
 */
bool isValidSshCertificate(const git_cert_hostkey *key, const char *host, const cred_type &creds)
{
    return host && std::holds_alternative<SSHKey>(creds) && (key->type & GIT_CERT_SSH_SHA1);
}

/**
 * Load an OpenSSH known_hosts file. Returns nullptr if it cannot be read;
 * otherwise the caller must free the result with libssh2_knownhost_free().
 */
LIBSSH2_KNOWNHOSTS *loadKnownHosts(LIBSSH2_SESSION *session, const QString &path)
{
    LIBSSH2_KNOWNHOSTS *hosts = libssh2_knownhost_init(session);
    if (!hosts)
        return nullptr;
    if (libssh2_knownhost_readfile(hosts, QFile::encodeName(path).constData(), LIBSSH2_KNOWNHOST_FILE_OPENSSH) < 0) {
        libssh2_knownhost_free(hosts);
        return nullptr;
    }
    return hosts;
}

/**
 * Look for a known_hosts entry for host:port whose public key has the same
 * SHA-1 fingerprint as the key presented by the server.
 *
 * Older libgit2 versions only expose a SHA-1 fingerprint of the server's host
 * key, not the key itself, so each stored key is decoded and hashed with SHA-1
 * for comparison. libssh2_knownhost_check() then confirms the entry belongs to
 * this host (which also handles hashed host names).
 */
bool matchesKnownHostKey(LIBSSH2_KNOWNHOSTS *hosts, const git_cert_hostkey *key, const char *host, int port)
{
    // known_hosts stores non-default ports as "[host]:port"
    const QByteArray name = port == 22 ? QByteArray(host) : QByteArray("[") + host + "]:" + QByteArray::number(port);
    libssh2_knownhost *entry = nullptr, *prev = nullptr;
    while (libssh2_knownhost_get(hosts, &entry, prev) == 0) {
        prev = entry;
        const QByteArray raw = QByteArray::fromBase64(entry->key ? QByteArray(entry->key) : QByteArray());
        if (raw.isEmpty())
            continue;
        const QByteArray hash = QCryptographicHash::hash(raw, QCryptographicHash::Sha1);
        if (std::memcmp(hash.constData(), key->hash_sha1, 20) == 0 &&
                libssh2_knownhost_check(hosts, name.constData(), raw.constData(), raw.size(),
                                        LIBSSH2_KNOWNHOST_TYPE_PLAIN | LIBSSH2_KNOWNHOST_KEYENC_RAW,
                                        nullptr) == LIBSSH2_KNOWNHOST_CHECK_MATCH)
            return true;
    }
    return false;
}

/**
 * Check the server's host key against the known_hosts file at knownHostsPath.
 */
bool isKnownHostKey(const git_cert_hostkey *key, const char *host, int port, const QString &knownHostsPath)
{
    LIBSSH2_SESSION *session = libssh2_session_init();
    if (!session)
        return false;
    bool matched = false;
    if (LIBSSH2_KNOWNHOSTS *hosts = loadKnownHosts(session, knownHostsPath)) {
        matched = matchesKnownHostKey(hosts, key, host, port);
        libssh2_knownhost_free(hosts);
    }
    libssh2_session_free(session);
    return matched;
}

} // namespace

GitJob::GitJob(cred_type cred) :
    m_cred(cred)
{
    git_libgit2_init();
}

GitJob::~GitJob()
{
    git_libgit2_shutdown();
}

void GitJob::configureVerification(git_remote_callbacks &callbacks)
{
    callbacks.certificate_check = [](git_cert * cert, int, const char *host, void *data) -> int {
        auto *payload = static_cast<PayloadCB *>(data);
        if (!cert)
            return std::holds_alternative<SSHKey>(payload->creds) ? GIT_ECERTIFICATE : GIT_PASSTHROUGH;
        if (cert->cert_type != GIT_CERT_HOSTKEY_LIBSSH2)
            return GIT_PASSTHROUGH; // not an SSH host key (e.g. TLS): let libgit2 verify it
        auto *key = reinterpret_cast<git_cert_hostkey *>(cert);
        if (!isValidSshCertificate(key, host, payload->creds))
            return GIT_ECERTIFICATE;
        const QString &knownHosts = std::get<SSHKey>(payload->creds).known_hosts;
        return isKnownHostKey(key, host, payload->port, knownHosts) ? 0 : GIT_ECERTIFICATE;
    };
}

int GitJob::credentialsCB(git_cred **out, const char *url, const char *username_from_url,
                          unsigned int allowed_types, void *payload)
{
    UNUSED(url);
    PayloadCB *p = (PayloadCB *)payload;

    if (!username_from_url) { // we required here that the username must be provided directly in url (maybe improve later on)
        qWarning() << "[GitJob] credentials_cb : no username provided";
        p->err = ErrorCodeCB::NoUsername;
        return (int) GIT_EUSER;
    }

    if (p->called) {
        qWarning() << "[GitJob] credentials_cb : cb already called, probably invalid creds";
        p->err = ErrorCodeCB::InvalidCreds;
        return (int) GIT_EUSER;
    }
    p->called = true;

    auto v =  overload {
        [](const HTTP & x)
        {
            UNUSED(x);
            qDebug() << "[GitJob] credentialsCB : HTTP ";
            qWarning() << "[GitJob] credentialsCB : callback should never be call for HTTP";
            return (int) GIT_EUSER;
        },
        [allowed_types, &out, &username_from_url, &p](const HTTPUserPass & x)
        {
            qDebug() << "[GitJob] credentialsCB : HTTPUserPass ";
            if (!(allowed_types & GIT_CREDTYPE_USERPASS_PLAINTEXT)) {
                qWarning() << "[GitJob] credentials_cb : allowed_types is invalid for HTTPUserPass creds";
                p->err = ErrorCodeCB::UrlTypeDoNotMatchCreds;
                return (int) GIT_EUSER;
            }
            return git_cred_userpass_plaintext_new(out, username_from_url, x.pass.toLocal8Bit().constData());
        },
        [allowed_types, &out, &username_from_url, &p](const SSHKey & x)
        {
            qDebug() << "[GitJob] credentialsCB : SSHKey ";
            if (!(allowed_types & GIT_CREDTYPE_SSH_KEY)) {
                qWarning() << "[GitJob] credentials_cb : allowed_types is invalid for SSHKey creds";
                p->err = ErrorCodeCB::UrlTypeDoNotMatchCreds;
                return (int) GIT_EUSER;
            }
            return git_cred_ssh_key_new(out, username_from_url, x.pub_key.toLocal8Bit().constData(),
                                        x.priv_key.toLocal8Bit().constData(), x.passphrase.toLocal8Bit().constData());
        }
    };
    auto ret = std::visit(v, p->creds);
    return ret;
}
