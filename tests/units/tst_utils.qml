import QtQuick 2.9
import QtTest 1.2
import TestsUtils 1.0
import Utils 1.0

TestCase {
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
