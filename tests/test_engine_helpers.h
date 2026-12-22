#ifndef SCHNELLE_UMLAUTE_TESTS_TEST_ENGINE_HELPERS_H
#define SCHNELLE_UMLAUTE_TESTS_TEST_ENGINE_HELPERS_H

// Shared engine integration test helpers used by testschnelleumlaute and
// testwaylandv2. Kept header-only so each test binary stays self-contained.

#include <unistd.h>
#include <csignal>
#include <cstdio>
#include <string>
#include <utility>
#include <vector>
#include <fcitx-config/rawconfig.h>
#include <fcitx-utils/key.h>
#include <fcitx/addonmanager.h>
#include <fcitx/inputcontext.h>
#include <fcitx/inputcontextmanager.h>
#include <fcitx/inputpanel.h>
#include <fcitx/instance.h>
#include "src/hand_classifier.h"
#include "testfrontend_public.h"

namespace fcitx {

// Last test number entered. Updated at the top of each scheduled lambda so a
// SIGABRT (FCITX_ASSERT failure) or SIGSEGV writes the most recently entered
// test ID to stderr before the default handler dumps the core or ASan report.
// Without this, a CI failure points at "testschnelleumlaute aborted" and
// triage has to guess from interleaved logs which test case was running.
inline volatile std::sig_atomic_t g_currentTest = 0;

inline void crashHandler(int signo) {
    // Use async-signal-safe write(2) to a fixed buffer. snprintf is glibc-
    // signal-safe in practice for trivial formats, but write+manual format
    // is portable.
    char buf[80];
    int len =
        std::snprintf(buf, sizeof(buf), "\n[CRASH] signal %d during test %d\n",
                      signo, static_cast<int>(g_currentTest));
    if (len > 0 && static_cast<size_t>(len) < sizeof(buf)) {
        ssize_t ignored = ::write(STDERR_FILENO, buf, static_cast<size_t>(len));
        (void)ignored;
    }
    // Chain to the default handler so core dumps / ASan reports still fire.
    std::signal(signo, SIG_DFL);
    std::raise(signo);
}

// Physical key codes (evdev+8, the X11/XKB/fcitx5 convention). These are the
// real US-QWERTY positions, which is what a US test keyboard reports; the
// engine never assumes a layout, it only compares the codes it is given.
inline constexpr int kCodeA = 38;
inline constexpr int kCodeS = 39;
inline constexpr int kCodeB = 56;
inline constexpr int kCodeT = 28;
inline constexpr int kCodeV = 55;
inline constexpr int kCodeSpace = 65;
inline constexpr int kCodeShiftL = 50;
inline constexpr int kCodeCtrlL = 37;
inline constexpr int kCodeLeft = 113;
inline constexpr int kCodeRight = 114;
inline constexpr int kCodeUp = 111;
inline constexpr int kCodeDown = 116;
inline constexpr int kCodeHome = 110;
inline constexpr int kCodeAltL = 64;
inline constexpr int kCodeAltGr = 108;
inline constexpr int kCodeHash = 20;
inline constexpr int kCodeO = 32;
inline constexpr int kCodeU = 30;
inline constexpr int kCodeE = 26;
inline constexpr int kCodeReturn = 36;
inline constexpr int kCodeBackSpace = 22;
inline constexpr int kCodeTab = 23;
inline constexpr int kCodeDelete = 119;
inline constexpr int kCodeComma = 59;
inline constexpr int kCodePeriod = 60;
inline constexpr int kCodeSuperL = 133;
inline constexpr int kCode1 = 10; // physical key for 1/!
inline constexpr int kCode2 = 11; // physical key for 2/@
inline constexpr int kCode8 = 17; // physical key for 8/*
inline constexpr int kCodeF = 41; // physical key for f
inline constexpr int kCodeJ = 44; // physical key for j
// Custom-leader keys for the dual-split tests. F (left half) / J (right half)
// and Z (left) / slash (right) are opposite-hand pairs; X sits on the SAME half
// as Z, which must switch the split off.
inline constexpr int kCodeZ = 52;
inline constexpr int kCodeX = 53;
inline constexpr int kCodeC = 54;
inline constexpr int kCodeSlash = 61;
inline constexpr int kCodeSection = 21; // physical key for §

// Helper: load mappings via setSubConfig (the path loadMappingsFromFile reads)
inline void
setMappings(Instance *instance,
            const std::vector<std::pair<std::string, std::string>> &entries) {
    auto *addon = instance->addonManager().addon("schnelle-umlaute", true);
    RawConfig mc;
    for (size_t i = 0; i < entries.size(); ++i) {
        mc.setValueByPath(std::to_string(i) + "/Input", entries[i].first);
        mc.setValueByPath(std::to_string(i) + "/Output", entries[i].second);
    }
    addon->setSubConfig("mappings.txt", mc);
}

// Helper: create IC and activate schnelle-umlaute
inline ICUUID createAndActivate(Instance * /*instance*/,
                                AddonInstance *testfrontend,
                                const std::string &name) {
    auto uuid = testfrontend->call<ITestFrontend::createInputContext>(name);
    testfrontend->call<ITestFrontend::keyEvent>(uuid, Key("Control+space"),
                                                false);
    return uuid;
}

// customCode/custom2Code are the physical keys behind the custom leaders, as
// the editor captures them. They are what makes a leader active: left at
// kNoKeyCode, the leader has no key and triggers nothing, whatever character
// is stored alongside it (see TEST 153).
inline void configureLeaders(Instance *instance, bool space, bool left,
                             bool right, bool up, bool down, bool alt,
                             const std::string &custom = "",
                             const std::string &custom2 = "",
                             int customCode = fcitx::kNoKeyCode,
                             int custom2Code = fcitx::kNoKeyCode,
                             bool leftReverse = false,
                             bool rightReverse = false,
                             bool upReverse = false, bool downReverse = false,
                             bool altReverse = false, bool altGrReverse = false,
                             // Independent of alt: alt enables the left Alt,
                             // altGr the right Alt / ISO_Level3_Shift. These
                             // and the custom-leader reverse flags are appended
                             // last so the many positional call sites stay
                             // valid.
                             bool altGr = false, bool customReverse = false,
                             bool custom2Reverse = false,
                             bool spaceReverse = false) {
    auto *addon = instance->addonManager().addon("schnelle-umlaute", true);
    RawConfig config;
    config.setValueByPath("Delay/Lowercase", "400");
    config.setValueByPath("Delay/Uppercase", "700");
    config.setValueByPath("Leader/Space", space ? "True" : "False");
    config.setValueByPath("Leader/SpaceReverse",
                          spaceReverse ? "True" : "False");
    config.setValueByPath("Leader/Left", left ? "True" : "False");
    config.setValueByPath("Leader/Right", right ? "True" : "False");
    config.setValueByPath("Leader/Up", up ? "True" : "False");
    config.setValueByPath("Leader/Down", down ? "True" : "False");
    config.setValueByPath("Leader/Alt", alt ? "True" : "False");
    config.setValueByPath("Leader/AltGr", altGr ? "True" : "False");
    config.setValueByPath("Leader/LeftReverse", leftReverse ? "True" : "False");
    config.setValueByPath("Leader/RightReverse",
                          rightReverse ? "True" : "False");
    config.setValueByPath("Leader/UpReverse", upReverse ? "True" : "False");
    config.setValueByPath("Leader/DownReverse", downReverse ? "True" : "False");
    config.setValueByPath("Leader/AltReverse", altReverse ? "True" : "False");
    config.setValueByPath("Leader/AltGrReverse",
                          altGrReverse ? "True" : "False");
    config.setValueByPath("Leader/Custom/CustomKeyEnabled",
                          custom.empty() ? "False" : "True");
    config.setValueByPath("Leader/Custom/CustomKey", custom);
    config.setValueByPath("Leader/Custom/CustomKeyCode",
                          std::to_string(customCode));
    config.setValueByPath("Leader/Custom/CustomKeyReverse",
                          customReverse ? "True" : "False");
    config.setValueByPath("Leader/Custom/CustomKey2Enabled",
                          custom2.empty() ? "False" : "True");
    config.setValueByPath("Leader/Custom/CustomKey2", custom2);
    config.setValueByPath("Leader/Custom/CustomKey2Code",
                          std::to_string(custom2Code));
    config.setValueByPath("Leader/Custom/CustomKey2Reverse",
                          custom2Reverse ? "True" : "False");
    config.setValueByPath("AppFilter/Mode", "Disabled");
    addon->setConfig(config);
    setMappings(instance, {
                              {"a", "\xc3\xa4"},
                              {"o", "\xc3\xb6"},
                              {"u", "\xc3\xbc"},
                              {"s", "\xc3\x9f"},
                              {"A", "\xc3\x84"},
                              {"O", "\xc3\x96"},
                              {"U", "\xc3\x9c"},
                          });
}

// Get current client preedit text from any active IC with non-empty preedit
inline std::string getClientPreedit(Instance *instance) {
    std::string result;
    instance->inputContextManager().foreach([&](InputContext *ic) {
        auto text = ic->inputPanel().clientPreedit().toString();
        if (!text.empty()) {
            result = text;
            return false;
        }
        return true;
    });
    return result;
}

} // namespace fcitx

#endif
