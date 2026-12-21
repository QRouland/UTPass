import QtQuick 2.9
import QtTest 1.2
import TestsUtils 1.0
import Utils 1.0

TestCase {
    function test_totp_result() {
        var good = Utils.totp("otpauth://totp/Test?secret=GEZDGNBVGY3TQOJQGEZDGNBVGY3TQOJQ");
        verify(/^\d{6}$/.test(good.code));
        compare(good.error, "");
        var bad = Utils.totp("otpauth://totp/Test?secret=invalid!");
        compare(bad.code, "");
        verify(bad.error.length > 0);
        verify(bad.error.indexOf("invalid!") === -1);
    }
    function test_removeFile() {
        var tempPath = TestUtils.getTempPath();
        var tempUrl = "file://" + tempPath;
        TestUtils.copyFolder(Qt.resolvedUrl("../assets"), tempUrl);
        var path = tempPath + "/archive.zip";
        verify(Utils.fileExists(path));
        verify(Utils.rmFile(path));
        verify(!Utils.fileExists(path));
        TestUtils.copyFolder(Qt.resolvedUrl("../assets"), tempUrl);
        verify(Utils.rmFile(tempUrl + "/archive.zip"));
        verify(!Utils.fileExists(path));
        Utils.rmDir(tempUrl);
    }

    function test_unzip() {
        var tempPath = TestUtils.getTempPath() + "/password-store";
        var zipUrl = Qt.resolvedUrl("../assets/archive.zip");
        var r = Utils.unzip(zipUrl, tempPath);
        verify(r, "Unzip return an error %1".arg(zipUrl));
    }

    name: "utils"
}
