.pragma library

// GNU pass stores the password on the first line; later lines are often
// "key: value" fields such as "login: alice" or "url: https://example.com".
// Field keys are letters, digits, spaces, '.', '_' or '-'. A colon followed by
// "//" (as in "https://..." or "otpauth://...") does not start a value.
var fieldPattern = /^\s*([A-Za-z0-9_.-][A-Za-z0-9 _.-]*?)\s*:(?!\/\/)\s*(.*)$/;

// Returns the text to put on the clipboard for line number `index` (0-based).
function copyValue(line, index) {
    if (index === 0)
        return line;
    var match = fieldPattern.exec(line);
    return match ? match[2] : line;
}

function clipboardValue(isTotp, otp, value) {
    return isTotp ? (otp || null) : value;
}

// Tells whether line number `index` (0-based) is shown on the password page.
// The password is always the first line; otpauth lines are TOTP secrets.
function showLine(index, isTotp, showPassword, showOtpauth) {
    if (isTotp && !showOtpauth)
        return false;
    if (index === 0)
        return showPassword;
    return true;
}

var mask = "••••••••";

// Text shown instead of a hidden line: its label followed by a mask, so the
// value stays hidden while the line keeps its copy button.
function placeholderText(isTotp, passwordLabel, otpLabel) {
    return (isTotp ? otpLabel : passwordLabel) + " " + mask;
}
