#ifndef TEST_SERVERS_H
#define TEST_SERVERS_H

// Real, local Git servers for the synchronisation tests. They let the tests
// fetch over HTTP(S) and SSH exactly as the app does, without network access
// or real accounts.

#include <QDir>
#include <QFile>
#include <QHash>
#include <QProcess>
#include <QProcessEnvironment>
#include <QStandardPaths>
#include <QTcpServer>
#include <QTcpSocket>
#include <QThread>
#include <QUrl>

/**
 * Minimal smart-HTTP Git server: a QTcpServer that checks HTTP Basic
 * authentication and hands each request to `git http-backend` as a CGI
 * script. libgit2 does not speak the "dumb" HTTP protocol, so a plain file
 * server would not do.
 *
 * The server runs in the test's main thread; it handles requests while the
 * test waits with QTRY_COMPARE, which keeps the event loop running.
 */
class GitHttpServer
{
public:
    /**
     * @param projectRoot Directory containing the bare repositories to serve.
     * @param user, password Required Basic credentials; leave user empty to allow anonymous access.
     */
    GitHttpServer(const QString &projectRoot, const QString &user = QString(), const QString &password = QString())
        : m_root(projectRoot), m_user(user), m_password(password)
    {
        QObject::connect(&m_server, &QTcpServer::newConnection, &m_server, [this] {
            while (QTcpSocket *socket = m_server.nextPendingConnection())
            {
                QObject::connect(socket, &QTcpSocket::readyRead, socket, [this, socket] { onReadyRead(socket); });
                QObject::connect(socket, &QTcpSocket::disconnected, socket, &QObject::deleteLater);
            }
        });
    }

    bool listen()
    {
        return m_server.listen(QHostAddress::LocalHost, 0);
    }

    /** URL of a repository below projectRoot, with the username (if any) in the URL as the app requires. */
    QString url(const QString &repoName) const
    {
        const QString userPart = m_user.isEmpty() ? QString() : m_user + "@";
        return "http://" + userPart + "127.0.0.1:" + QString::number(m_server.serverPort()) + "/" + repoName;
    }

    int rejectedRequests = 0;   ///< requests answered with 401 Unauthorized
    int authorizedRequests = 0; ///< requests that carried the right credentials (or needed none)

private:
    struct Request {
        QByteArray method, path, query;
        QHash<QByteArray, QByteArray> headers; // lower-case names
        QByteArray body;
    };

    QTcpServer m_server;
    QString m_root, m_user, m_password;
    QHash<QTcpSocket *, QByteArray> m_buffers;

    void onReadyRead(QTcpSocket *socket)
    {
        QByteArray &buffer = m_buffers[socket];
        buffer += socket->readAll();
        Request request;
        if (!parseRequest(buffer, request))
            return; // wait for more data
        m_buffers.remove(socket);
        socket->write(respond(request));
        socket->disconnectFromHost(); // "Connection: close": libgit2 reconnects for the next request
    }

    /** Returns true once buffer holds a complete request (Content-Length or chunked body). */
    static bool parseRequest(const QByteArray &buffer, Request &request)
    {
        const int headerEnd = buffer.indexOf("\r\n\r\n");
        if (headerEnd < 0)
            return false;
        const QList<QByteArray> lines = buffer.left(headerEnd).split('\n');
        const QList<QByteArray> requestLine = lines.first().trimmed().split(' ');
        if (requestLine.size() < 2)
            return false;
        request.method = requestLine[0];
        const QByteArray target = requestLine[1];
        const int question = target.indexOf('?');
        request.path = question < 0 ? target : target.left(question);
        request.query = question < 0 ? QByteArray() : target.mid(question + 1);
        for (int i = 1; i < lines.size(); ++i) {
            const int colon = lines[i].indexOf(':');
            if (colon > 0)
                request.headers.insert(lines[i].left(colon).trimmed().toLower(), lines[i].mid(colon + 1).trimmed());
        }

        const QByteArray rest = buffer.mid(headerEnd + 4);
        if (request.headers.value("transfer-encoding").toLower() == "chunked")
            return decodeChunked(rest, request.body);
        const int length = request.headers.value("content-length", "0").toInt();
        if (rest.size() < length)
            return false;
        request.body = rest.left(length);
        return true;
    }

    static bool decodeChunked(const QByteArray &data, QByteArray &body)
    {
        body.clear();
        int pos = 0;
        while (true) {
            const int lineEnd = data.indexOf("\r\n", pos);
            if (lineEnd < 0)
                return false;
            bool ok = false;
            const int size = data.mid(pos, lineEnd - pos).split(';').first().toInt(&ok, 16);
            if (!ok)
                return false;
            pos = lineEnd + 2;
            if (size == 0)
                return data.indexOf("\r\n", pos) >= 0; // final (empty) trailer line
            if (data.size() < pos + size + 2)
                return false;
            body += data.mid(pos, size);
            pos += size + 2;
        }
    }

    bool isAuthorized(const Request &request) const
    {
        if (m_user.isEmpty())
            return true;
        const QByteArray expected = "Basic " + (m_user + ":" + m_password).toUtf8().toBase64();
        return request.headers.value("authorization") == expected;
    }

    QByteArray respond(const Request &request)
    {
        if (!isAuthorized(request)) {
            ++rejectedRequests;
            return "HTTP/1.1 401 Unauthorized\r\nWWW-Authenticate: Basic realm=\"test\"\r\n"
                   "Content-Length: 0\r\nConnection: close\r\n\r\n";
        }
        ++authorizedRequests;

        // Run git http-backend as a CGI script, see git-http-backend(1).
        QProcessEnvironment env = QProcessEnvironment::systemEnvironment();
        env.insert("GIT_PROJECT_ROOT", m_root);
        env.insert("GIT_HTTP_EXPORT_ALL", "1");
        env.insert("GATEWAY_INTERFACE", "CGI/1.1");
        env.insert("SERVER_PROTOCOL", "HTTP/1.1");
        env.insert("REQUEST_METHOD", QString::fromLatin1(request.method));
        env.insert("PATH_INFO", QUrl::fromPercentEncoding(request.path));
        env.insert("QUERY_STRING", QString::fromLatin1(request.query));
        env.insert("CONTENT_TYPE", QString::fromLatin1(request.headers.value("content-type")));
        env.insert("CONTENT_LENGTH", QString::number(request.body.size()));
        env.insert("REMOTE_ADDR", "127.0.0.1");
        if (!m_user.isEmpty())
            env.insert("REMOTE_USER", m_user);
        if (request.headers.contains("git-protocol"))
            env.insert("GIT_PROTOCOL", QString::fromLatin1(request.headers.value("git-protocol")));

        QProcess backend;
        backend.setProcessEnvironment(env);
        backend.start("git", {"http-backend"});
        backend.write(request.body);
        backend.closeWriteChannel();
        backend.waitForFinished(10000);
        const QByteArray output = backend.readAllStandardOutput();

        // CGI output: headers, a blank line, then the body. "Status:" sets the HTTP status.
        int split = output.indexOf("\r\n\r\n");
        int separator = 4;
        if (split < 0) {
            split = output.indexOf("\n\n");
            separator = 2;
        }
        const QByteArray cgiHeaders = split < 0 ? QByteArray() : output.left(split);
        const QByteArray body = split < 0 ? output : output.mid(split + separator);
        QByteArray status = "200 OK";
        QByteArray headers;
        for (const QByteArray &line : cgiHeaders.split('\n')) {
            const QByteArray trimmed = line.trimmed();
            if (trimmed.toLower().startsWith("status:"))
                status = trimmed.mid(7).trimmed();
            else if (!trimmed.isEmpty())
                headers += trimmed + "\r\n";
        }
        return "HTTP/1.1 " + status + "\r\n" + headers + "Content-Length: " + QByteArray::number(body.size()) +
               "\r\nConnection: close\r\n\r\n" + body;
    }
};

/**
 * A throwaway OpenSSH server on 127.0.0.1, run as the current user with its
 * own configuration, host key and authorized_keys in a temporary directory.
 * Git runs `git-upload-pack` through it exactly as on a real server.
 */
class SshServer
{
public:
    ~SshServer()
    {
        if (m_process.state() != QProcess::NotRunning) {
            m_process.kill();
            m_process.waitForFinished();
        }
    }

    /** Path of the sshd binary, or an empty string if OpenSSH's server is not installed. */
    static QString sshdPath()
    {
        for (const QString &candidate : {QString("/usr/bin/sshd"), QString("/usr/sbin/sshd")})
            if (QFile::exists(candidate))
                return candidate;
        return QString();
    }

    /**
     * Generate a host key, authorize authorizedPublicKey and start sshd in dir.
     * Returns false (with a reason in error()) if the server did not come up.
     */
    bool start(const QString &dir, const QByteArray &authorizedPublicKey)
    {
        const QString hostKey = dir + "/host_key";
        if (!generateKey(hostKey)) {
            m_error = "ssh-keygen failed";
            return false;
        }
        QFile authorized(dir + "/authorized_keys");
        if (!authorized.open(QIODevice::WriteOnly) || authorized.write(authorizedPublicKey) < 0) {
            m_error = "cannot write authorized_keys";
            return false;
        }
        authorized.close();

        // Ask the OS for a free port. Another process could take it before sshd
        // binds it, but that is unlikely enough for a test.
        {
            QTcpServer probe;
            if (!probe.listen(QHostAddress::LocalHost, 0)) {
                m_error = "no free port";
                return false;
            }
            m_port = probe.serverPort();
        }

        QFile config(dir + "/sshd_config");
        if (!config.open(QIODevice::WriteOnly)) {
            m_error = "cannot write sshd_config";
            return false;
        }
        config.write(QString("Port %1\n"
                             "ListenAddress 127.0.0.1\n"
                             "HostKey %2\n"
                             "PidFile %3/sshd.pid\n"
                             "AuthorizedKeysFile %3/authorized_keys\n"
                             "StrictModes no\n"          // temporary dirs are not owned the way sshd wants
                             "UsePAM no\n"               // non-root sshd cannot use PAM
                             "PasswordAuthentication no\n"
                             "KbdInteractiveAuthentication no\n"
                             "PubkeyAuthentication yes\n")
                     .arg(m_port).arg(hostKey, dir).toUtf8());
        config.close();

        // -D: stay in the foreground, -e: log to stderr. sshd requires an absolute path.
        m_process.setProcessChannelMode(QProcess::MergedChannels);
        m_process.start(sshdPath(), {"-D", "-e", "-f", dir + "/sshd_config"});
        if (!m_process.waitForStarted()) {
            m_error = "sshd did not start";
            return false;
        }
        for (int attempt = 0; attempt < 50; ++attempt) {
            QTcpSocket socket;
            socket.connectToHost(QHostAddress::LocalHost, m_port);
            if (socket.waitForConnected(100))
                return true;
            if (m_process.state() == QProcess::NotRunning)
                break;
            QThread::msleep(100);
        }
        m_error = "sshd is not listening: " + QString::fromUtf8(m_process.readAll());
        return false;
    }

    /** Create an unencrypted ed25519 key pair at path and path + ".pub". */
    static bool generateKey(const QString &path)
    {
        return QProcess::execute("ssh-keygen", {"-q", "-t", "ed25519", "-N", "", "-C", "test", "-f", path}) == 0;
    }

    /** known_hosts line for this server, e.g. "[127.0.0.1]:2222 ssh-ed25519 AAAA...". */
    QByteArray knownHostsLine(const QString &publicKeyPath) const
    {
        QFile key(publicKeyPath);
        if (!key.open(QIODevice::ReadOnly))
            return QByteArray();
        return "[127.0.0.1]:" + QByteArray::number(m_port) + " " + key.readAll().trimmed() + "\n";
    }

    /** ssh:// URL of an absolute repository path on this server, for the current user. */
    QString url(const QString &repoPath) const
    {
        return QString("ssh://%1@127.0.0.1:%2%3").arg(qEnvironmentVariable("USER")).arg(m_port).arg(repoPath);
    }

    quint16 port() const
    {
        return m_port;
    }
    QString error() const
    {
        return m_error;
    }
    QString log()
    {
        return QString::fromUtf8(m_process.readAll());
    }

private:
    QProcess m_process;
    quint16 m_port = 0;
    QString m_error;
};

#endif // TEST_SERVERS_H
