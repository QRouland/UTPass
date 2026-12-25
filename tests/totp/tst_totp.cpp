#include <QtTest>
#include "../../plugins/Utils/totp.h"

// RFC 6238 appendix B seeds, base32 encoded.
static const QString SHA1_SECRET = "GEZDGNBVGY3TQOJQGEZDGNBVGY3TQOJQ";
static const QString SHA256_SECRET = "GEZDGNBVGY3TQOJQGEZDGNBVGY3TQOJQGEZDGNBVGY3TQOJQGEZA";
static const QString SHA512_SECRET =
    "GEZDGNBVGY3TQOJQGEZDGNBVGY3TQOJQGEZDGNBVGY3TQOJQGEZDGNBVGY3TQOJQ"
    "GEZDGNBVGY3TQOJQGEZDGNBVGY3TQOJQGEZDGNA";

class TotpTest : public QObject
{
    Q_OBJECT
private slots:
    void rfc6238_data();
    void rfc6238();
    void defaults();
    void uriFromLine();
    void name();
    void invalid();
    void errors();
    void base32Validation();
};

void TotpTest::rfc6238_data()
{
    QTest::addColumn<QString>("algorithm");
    QTest::addColumn<QString>("secret");
    QTest::addColumn<qint64>("time");
    QTest::addColumn<QString>("expected");
    const QList<QPair<qint64, QStringList>> vectors = {
        {59, {"94287082", "46119246", "90693936"}},
        {1111111109, {"07081804", "68084774", "25091201"}},
        {1111111111, {"14050471", "67062674", "99943326"}},
        {1234567890, {"89005924", "91819424", "93441116"}},
        {2000000000, {"69279037", "90698825", "38618901"}},
        {20000000000, {"65353130", "77737706", "47863826"}},
    };
    const QStringList algorithms = {"SHA1", "SHA256", "SHA512"};
    const QStringList secrets = {SHA1_SECRET, SHA256_SECRET, SHA512_SECRET};
    for (const auto &vector : vectors)
        for (int i = 0; i < 3; ++i)
            QTest::newRow(qPrintable(QString("%1@%2").arg(algorithms[i]).arg(vector.first)))
                    << algorithms[i] << secrets[i] << vector.first << vector.second[i];
}

void TotpTest::rfc6238()
{
    QFETCH(QString, algorithm);
    QFETCH(QString, secret);
    QFETCH(qint64, time);
    QFETCH(QString, expected);
    QString uri = QString("otpauth://totp/Test?secret=%1&algorithm=%2&digits=8").arg(secret, algorithm);
    QCOMPARE(Totp::code(uri, time), expected);
}

void TotpTest::defaults()
{
    // Six digits, 30 second period and SHA1 unless specified; lower-case secrets are accepted.
    QString uri = "otpauth://totp/Example%20Account:alice+example@example.com?secret="
                  + SHA1_SECRET.toLower() + "&issuer=Example+Account";
    QCOMPARE(Totp::code(uri, 59), QString("287082"));
    QCOMPARE(Totp::code(uri, 1111111109), QString("081804"));
    // With a 60 second period, time 119 is in step 1, which is time 59 with the default period.
    QCOMPARE(Totp::code(uri + "&period=60", 119), QString("287082"));
    QVERIFY(Totp::code(uri + "&period=60", 59) != QString("287082"));
}

void TotpTest::uriFromLine()
{
    const QString uri = "otpauth://totp/Example:alice?secret=" + SHA1_SECRET;
    QCOMPARE(Totp::uriFromLine(uri), uri);
    QCOMPARE(Totp::uriFromLine("  " + uri + "  "), uri);
    QCOMPARE(Totp::uriFromLine("otp: " + uri), uri);
    QCOMPARE(Totp::uriFromLine("login: alice"), QString());
    QCOMPARE(Totp::uriFromLine("https://example.com"), QString());
    QCOMPARE(Totp::uriFromLine("otpauth://hotp/Example?secret=" + SHA1_SECRET + "&counter=1"), QString());
}

void TotpTest::name()
{
    const QString secret = "?secret=" + SHA1_SECRET;
    QCOMPARE(Totp::name("otpauth://totp/Example%20Account:alice+x@example.com" + secret + "&issuer=Example+Account"),
             QString("Example Account"));
    QCOMPARE(Totp::name("otpauth://totp/Example%20Account:alice@example.com" + secret), QString("Example Account"));
    QCOMPARE(Totp::name("otpauth://totp/alice@example.com" + secret), QString("alice@example.com"));
    QCOMPARE(Totp::name("otpauth://totp/Label" + secret + "&issuer=Issuer%20Name"), QString("Issuer Name"));
    QCOMPARE(Totp::name("otpauth://totp/" + secret), QString());
    QVERIFY(!Totp::name("otpauth://totp/" + secret).contains(SHA1_SECRET));
}

void TotpTest::invalid()
{
    QCOMPARE(Totp::code("otpauth://totp/Example", 59), QString());
    QCOMPARE(Totp::code("otpauth://totp/Example?secret=not-base32!", 59), QString());
    QCOMPARE(Totp::code("otpauth://totp/Example?secret=" + SHA1_SECRET + "&algorithm=MD5", 59), QString());
    QCOMPARE(Totp::code("otpauth://totp/Example?secret=" + SHA1_SECRET + "&digits=5", 59), QString());
    QCOMPARE(Totp::code("otpauth://totp/Example?secret=" + SHA1_SECRET + "&period=0", 59), QString());
    QCOMPARE(Totp::code("https://totp/Example?secret=" + SHA1_SECRET, 59), QString());
}

void TotpTest::errors()
{
    Totp::Error error = Totp::Error::None;
    Totp::code("https://totp/Example", 59, &error);
    QCOMPARE(error, Totp::Error::InvalidUri);
    Totp::code("otpauth://totp/Example", 59, &error);
    QCOMPARE(error, Totp::Error::InvalidSecret);
    Totp::code("otpauth://totp/Example?secret=" + SHA1_SECRET + "&algorithm=MD5", 59, &error);
    QCOMPARE(error, Totp::Error::InvalidAlgorithm);
    Totp::code("otpauth://totp/Example?secret=" + SHA1_SECRET + "&digits=5", 59, &error);
    QCOMPARE(error, Totp::Error::InvalidDigits);
    Totp::code("otpauth://totp/Example?secret=" + SHA1_SECRET + "&period=0", 59, &error);
    QCOMPARE(error, Totp::Error::InvalidPeriod);
    Totp::code("otpauth://totp/Example?secret=" + SHA1_SECRET, -1, &error);
    QCOMPARE(error, Totp::Error::InvalidTime);
    QCOMPARE(Totp::code("otpauth://totp/Example?secret=" + SHA1_SECRET, 59, &error), QString("287082"));
    QCOMPARE(error, Totp::Error::None);
}

void TotpTest::base32Validation()
{
    const QString prefix = "otpauth://totp/Test?secret=";
    const QStringList valid = {"MY", "MY======", "MZXQ", "MZXQ====", "MZXW6", "MZXW6===",
                               "MZXW6YQ", "MZXW6YQ=", "MZXW6YTB", "mzxw-6ytb"};
    const QStringList invalid = {"M", "MZX", "MZXW6Y", "MZ", "MZ======", "MZXR",
                                 "MZXW7", "MZXW6YR", "MY=", "MY=======", "MY=====A",
                                 "M=Y======", "MZXW6YTB=", "========"};
    for (const QString &secret : valid)
        QVERIFY2(!Totp::code(prefix + secret, 59).isEmpty(), qPrintable(secret));
    for (const QString &secret : invalid) {
        Totp::Error error;
        QVERIFY2(Totp::code(prefix + secret, 59, &error).isEmpty(), qPrintable(secret));
        QCOMPARE(error, Totp::Error::InvalidSecret);
    }
}

QTEST_APPLESS_MAIN(TotpTest)
#include "tst_totp.moc"
