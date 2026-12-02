#include <QDebug>
#include <QCryptographicHash>
#include <libssh2.h>
#include <cstring>

#include "gitjob.h"
#include "../utils.h"

extern "C" {
#include <git2.h>
}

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
    callbacks.certificate_check = [](git_cert *cert, int, const char *host, void *data) -> int {
        auto *payload = static_cast<PayloadCB *>(data);
        if (!cert)
            return std::holds_alternative<SSHKey>(payload->creds) ? GIT_ECERTIFICATE : GIT_PASSTHROUGH;
        if (cert->cert_type != GIT_CERT_HOSTKEY_LIBSSH2)
            return GIT_PASSTHROUGH;
        if (!host || !std::holds_alternative<SSHKey>(payload->creds)) return GIT_ECERTIFICATE;
        auto *key = reinterpret_cast<git_cert_hostkey *>(cert);
        if (!(key->type & GIT_CERT_SSH_SHA1)) return GIT_ECERTIFICATE;
        LIBSSH2_SESSION *session = libssh2_session_init();
        if (!session) return GIT_ECERTIFICATE;
        LIBSSH2_KNOWNHOSTS *hosts = libssh2_knownhost_init(session);
        bool matched = false;
        if (hosts && libssh2_knownhost_readfile(hosts, QFile::encodeName(std::get<SSHKey>(payload->creds).known_hosts).constData(), LIBSSH2_KNOWNHOST_FILE_OPENSSH) >= 0) {
            libssh2_knownhost *entry = nullptr, *prev = nullptr;
            QByteArray name = payload->port == 22 ? QByteArray(host) : QByteArray("[") + host + "]:" + QByteArray::number(payload->port);
            while (libssh2_knownhost_get(hosts, &entry, prev) == 0) {
                prev = entry;
                QByteArray raw = QByteArray::fromBase64(entry->key ? QByteArray(entry->key) : QByteArray());
                QByteArray hash = QCryptographicHash::hash(raw, QCryptographicHash::Sha1);
                if (!raw.isEmpty() && std::memcmp(hash.constData(), key->hash_sha1, 20) == 0 &&
                    libssh2_knownhost_check(hosts, name.constData(), raw.constData(), raw.size(),
                        LIBSSH2_KNOWNHOST_TYPE_PLAIN | LIBSSH2_KNOWNHOST_KEYENC_RAW, nullptr) == LIBSSH2_KNOWNHOST_CHECK_MATCH) {
                    matched = true; break;
                }
            }
        }
        if (hosts) libssh2_knownhost_free(hosts);
        libssh2_session_free(session);
        return matched ? 0 : GIT_ECERTIFICATE;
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
