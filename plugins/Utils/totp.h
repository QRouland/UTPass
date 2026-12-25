#ifndef TOTP_H
#define TOTP_H

#include <QString>

/**
 * @brief Time-based one-time passwords (RFC 6238) from otpauth:// URIs.
 *
 * Supports the Key Uri Format used by authenticator apps, e.g.
 * `otpauth://totp/Issuer:account?secret=BASE32&issuer=Issuer` with the
 * optional parameters `algorithm` (SHA1, SHA256, SHA512; default SHA1),
 * `digits` (6 to 8; default 6) and `period` (seconds; default 30).
 * A line may also carry a field prefix such as `otp: otpauth://totp/...`.
 */
namespace Totp {

enum class Error { None, InvalidUri, InvalidSecret, InvalidAlgorithm, InvalidDigits, InvalidPeriod, InvalidTime };

/**
 * @brief Extracts the otpauth://totp URI from a password file line.
 * @return The URI, or an empty string if the line holds no TOTP URI.
 */
QString uriFromLine(const QString &line);

/**
 * @brief Returns a human readable name for the account of a TOTP URI.
 *
 * Uses the `issuer` parameter, else the issuer prefix of the label
 * (`Issuer:account`), else the whole label. Never contains the secret.
 * @return The name, or an empty string if none is available.
 */
QString name(const QString &uri);

/**
 * @brief Computes the one-time password for the given URI at a Unix time.
 * @param error Optional output describing a failure, reset to None on success.
 * @return The zero-padded code, or an empty string on failure.
 */
QString code(const QString &uri, qint64 unixTime, Error *error = nullptr);

}

#endif
