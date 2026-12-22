import "../../qml/components/passfields.js" as PassFields
import QtQuick 2.9
import QtTest 1.2

TestCase {
    function test_first_line_is_copied_verbatim() {
        compare(PassFields.copyValue("login: s3cr3t", 0), "login: s3cr3t");
        compare(PassFields.copyValue("  p@ss:word  ", 0), "  p@ss:word  ");
    }

    function test_field_prefix_is_removed() {
        compare(PassFields.copyValue("login: alice", 1), "alice");
        compare(PassFields.copyValue("url: https://example.com/login", 2), "https://example.com/login");
        compare(PassFields.copyValue("Email:alice@example.com", 1), "alice@example.com");
        compare(PassFields.copyValue("user name :  alice", 1), "alice");
        compare(PassFields.copyValue("pin:", 1), "");
    }

    function test_lines_without_field_prefix_are_kept() {
        compare(PassFields.copyValue("https://example.com", 1), "https://example.com");
        compare(PassFields.copyValue("otpauth://totp/x?secret=ABC", 1), "otpauth://totp/x?secret=ABC");
        compare(PassFields.copyValue("just a note", 1), "just a note");
        compare(PassFields.copyValue(": leading colon", 1), ": leading colon");
    }

    function test_totp_copy_never_falls_back_to_secret() {
        compare(PassFields.clipboardValue(true, "", "otpauth://totp/test?secret=ABC"), null);
        compare(PassFields.clipboardValue(true, "123456", "secret"), "123456");
        compare(PassFields.clipboardValue(false, "", "alice"), "alice");
    }

    function test_show_line() {
        verify(PassFields.showLine(0, false, true, true));
        verify(!PassFields.showLine(0, false, false, true));
        verify(PassFields.showLine(2, false, false, true));
        verify(PassFields.showLine(2, true, true, true));
        verify(!PassFields.showLine(2, true, true, false));
        verify(!PassFields.showLine(0, true, true, false));
        verify(!PassFields.showLine(0, true, false, true));
    }

    function test_placeholder_text_uses_password_label() {
        compare(PassFields.placeholderText(false, "Password:", "OTP:"), "Password: ••••••••");
    }

    function test_placeholder_text_uses_otp_label_for_totp() {
        compare(PassFields.placeholderText(true, "Password:", "OTP:"), "OTP: ••••••••");
    }

    function test_placeholder_text_hides_value() {
        var text = PassFields.placeholderText(false, "Password:", "OTP:");
        verify(text.indexOf("s3cr3t") === -1);
        verify(text.indexOf("otpauth") === -1);
    }

    name: "passfields"
}
