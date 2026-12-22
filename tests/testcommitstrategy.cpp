// Unit tests for src/commit_strategy.h — pure header-only helpers with no
// fcitx5/Qt runtime dependency.

#include "src/commit_strategy.h"
#include "test_expect.h"

using namespace fcitx;

namespace {

void testCinnamonDesktopDetection() {
    EXPECT(isCinnamonDesktop("X-Cinnamon") == true);
    EXPECT(isCinnamonDesktop("cinnamon") == true);
    EXPECT(isCinnamonDesktop("X-Cinnamon:GNOME") == true);
    EXPECT(isCinnamonDesktop("GNOME:X-Cinnamon") == true);

    EXPECT(isCinnamonDesktop(nullptr) == false);
    EXPECT(isCinnamonDesktop("") == false);
    EXPECT(isCinnamonDesktop("sway") == false);
    EXPECT(isCinnamonDesktop("KDE") == false);
    EXPECT(isCinnamonDesktop("ubuntu:GNOME") == false);
    EXPECT(isCinnamonDesktop("Hyprland") == false);
}

void testFrontendDetection() {
    // Only Cinnamon + wayland_v2 enables atomic commits.
    EXPECT(isAtomicCommitFrontend("wayland_v2", true) == true);
    EXPECT(isAtomicCommitFrontend("wayland_v2", false) == false);

    // Other frontends stay non-atomic even on Cinnamon.
    EXPECT(isAtomicCommitFrontend("wayland", true) == false);
    EXPECT(isAtomicCommitFrontend("xim", true) == false);
    EXPECT(isAtomicCommitFrontend("dbus", true) == false);
    EXPECT(isAtomicCommitFrontend("testfrontend", true) == false);
    EXPECT(isAtomicCommitFrontend("", true) == false);
    EXPECT(isAtomicCommitFrontend("xim", false) == false);
    EXPECT(isAtomicCommitFrontend("dbus", false) == false);
}

void testPrintableCommitChar() {
    // Empty and ASCII control characters (including DEL 0x7F) are excluded.
    EXPECT(isPrintableCommitChar("") == false);
    EXPECT(isPrintableCommitChar("\n") == false);
    EXPECT(isPrintableCommitChar("\r") == false);
    EXPECT(isPrintableCommitChar("\t") == false);
    EXPECT(isPrintableCommitChar("\b") == false);
    EXPECT(isPrintableCommitChar("\x1b") == false);
    EXPECT(isPrintableCommitChar("\x7f") == false);

    // Space (0x20), printable ASCII, and multi-byte UTF-8 are accepted.
    EXPECT(isPrintableCommitChar(" ") == true);
    EXPECT(isPrintableCommitChar("a") == true);
    EXPECT(isPrintableCommitChar("u") == true);
    EXPECT(isPrintableCommitChar(",") == true);
    EXPECT(isPrintableCommitChar(".") == true);
    EXPECT(isPrintableCommitChar("~") == true);
    EXPECT(isPrintableCommitChar("\xc3\xa4") == true); // ä
    EXPECT(isPrintableCommitChar("\xc9\x99") == true); // ə
}

void testShouldMergePendingWithKey() {
    // Positive cases on wayland_v2.
    EXPECT(shouldMergePendingWithKey(true, true, false, " ") == true);
    EXPECT(shouldMergePendingWithKey(true, true, false, "u") == true);
    EXPECT(shouldMergePendingWithKey(true, true, false, ",") == true);
    EXPECT(shouldMergePendingWithKey(true, true, false, "\xc3\xa9") == true);

    // Negative cases: non-atomic frontend, no pending gesture, modifier held,
    // or non-printable key.
    EXPECT(shouldMergePendingWithKey(false, true, false, " ") == false);
    EXPECT(shouldMergePendingWithKey(true, false, false, " ") == false);
    EXPECT(shouldMergePendingWithKey(true, true, true, "c") == false);
    EXPECT(shouldMergePendingWithKey(true, true, false, "") == false);
    EXPECT(shouldMergePendingWithKey(true, true, false, "\r") == false);
    EXPECT(shouldMergePendingWithKey(true, true, false, "\x7f") == false);
}

} // namespace

int main() {
    testCinnamonDesktopDetection();
    testFrontendDetection();
    testPrintableCommitChar();
    testShouldMergePendingWithKey();
    return 0;
}
