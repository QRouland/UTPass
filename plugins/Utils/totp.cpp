#include "totp.h"

#include <QMessageAuthenticationCode>
#include <QRegularExpression>
#include <QUrl>
#include <QUrlQuery>

namespace {

bool base32Decode(const QString &input, QByteArray &out)
{
    const QString alphabet = "ABCDEFGHIJKLMNOPQRSTUVWXYZ234567";
    out.clear();
    quint32 buffer = 0;
    int bits = 0;
    int symbols = 0;
    int padding = 0;
    for (QChar c : input.toUpper()) {
        if (c == ' ' || c == '-')
            continue;
        if (c == '=') {
            ++padding;
            continue;
        }
        if (padding)
            return false;
        int value = alphabet.indexOf(c);
        if (value < 0)
            return false;
        ++symbols;
        buffer = (buffer << 5) | quint32(value);
        bits += 5;
        if (bits >= 8) {
            bits -= 8;
            out.append(char((buffer >> bits) & 0xff));
        }
    }
    const int remainder = symbols % 8;
    if (remainder != 0 && remainder != 2 && remainder != 4 && remainder != 5 && remainder != 7)
        return false;
    if (padding && (remainder == 0 || padding != 8 - remainder))
        return false;
    if (bits && (buffer & ((1u << bits) - 1)))
        return false;
    return !out.isEmpty();
}

} // namespace

QString Totp::uriFromLine(const QString &line)
{
    static const QRegularExpression pattern(
        "^\\s*(?:[A-Za-z0-9 _.-]+:\\s*)?(otpauth://totp/\\S+)\\s*$",
        QRegularExpression::CaseInsensitiveOption);
    QRegularExpressionMatch match = pattern.match(line);
    return match.hasMatch() ? match.captured(1) : QString();
}

QString Totp::name(const QString &uri)
{
    QUrl url(uri);
    QUrlQuery query(url);
    // Authenticator URIs often encode spaces in the issuer as '+'.
    QString issuer = query.queryItemValue("issuer", QUrl::FullyDecoded).replace('+', ' ').trimmed();
    if (!issuer.isEmpty())
        return issuer;
    QString label = url.path(QUrl::FullyDecoded);
    if (label.startsWith('/'))
        label.remove(0, 1);
    int colon = label.indexOf(':');
    if (colon > 0)
        return label.left(colon).trimmed();
    return label.trimmed();
}

QString Totp::code(const QString &uri, qint64 unixTime, Error *error)
{
    if (error)
        *error = Error::None;
    auto fail = [error](Error reason) {
        if (error)
            *error = reason;
        return QString();
    };
    QUrl url(uri);
    if (!url.isValid() || url.scheme().toLower() != "otpauth" || url.host().toLower() != "totp")
        return fail(Error::InvalidUri);

    QUrlQuery query(url);
    QByteArray key;
    if (!base32Decode(query.queryItemValue("secret", QUrl::FullyDecoded), key))
        return fail(Error::InvalidSecret);

    QCryptographicHash::Algorithm algorithm = QCryptographicHash::Sha1;
    const QString algorithmName = query.queryItemValue("algorithm").toUpper();
    if (algorithmName == "SHA256")
        algorithm = QCryptographicHash::Sha256;
    else if (algorithmName == "SHA512")
        algorithm = QCryptographicHash::Sha512;
    else if (!algorithmName.isEmpty() && algorithmName != "SHA1")
        return fail(Error::InvalidAlgorithm);

    bool ok = true;
    int digits = query.hasQueryItem("digits") ? query.queryItemValue("digits").toInt(&ok) : 6;
    if (!ok || digits < 6 || digits > 8)
        return fail(Error::InvalidDigits);
    int period = query.hasQueryItem("period") ? query.queryItemValue("period").toInt(&ok) : 30;
    if (!ok || period <= 0)
        return fail(Error::InvalidPeriod);
    if (unixTime < 0)
        return fail(Error::InvalidTime);

    quint64 counter = quint64(unixTime) / quint64(period);
    QByteArray message(8, 0);
    for (int i = 7; i >= 0; --i) {
        message[i] = char(counter & 0xff);
        counter >>= 8;
    }

    const QByteArray hash = QMessageAuthenticationCode::hash(message, key, algorithm);
    const int offset = hash[hash.size() - 1] & 0x0f;
    const quint32 binary = (quint32(hash[offset] & 0x7f) << 24) |
                           (quint32(quint8(hash[offset + 1])) << 16) |
                           (quint32(quint8(hash[offset + 2])) << 8) |
                           quint32(quint8(hash[offset + 3]));
    quint32 modulo = 1;
    for (int i = 0; i < digits; ++i)
        modulo *= 10;
    return QString::number(binary % modulo).rightJustified(digits, '0');
}
