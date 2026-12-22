// Integration tests for Cinnamon-only atomic Wayland input-method-v2 commit
// handling (Cinnamon 6.8 / muffin text-input-v3 + virtual-keyboard ordering).
//
// Uses MockFrontendInputContext (subclassing fcitx::InputContext) to exercise
// the real ic->frontendName() check and capture each commitString() call
// individually. Invoked twice by CTest:
//   testwaylandv2_cinnamon     (XDG_CURRENT_DESKTOP=X-Cinnamon, arg "cinnamon")
//   testwaylandv2_non_cinnamon (XDG_CURRENT_DESKTOP=sway, arg "non-cinnamon")

#include <chrono>
#include <csignal>
#include <cstring>
#include <functional>
#include <memory>
#include <string>
#include <thread>
#include <vector>
#include <fcitx-config/rawconfig.h>
#include <fcitx-utils/event.h>
#include <fcitx-utils/eventdispatcher.h>
#include <fcitx-utils/key.h>
#include <fcitx-utils/keysym.h>
#include <fcitx-utils/log.h>
#include <fcitx-utils/macros.h>
#include <fcitx-utils/testing.h>
#include <fcitx/addonmanager.h>
#include <fcitx/event.h>
#include <fcitx/focusgroup.h>
#include <fcitx/inputcontext.h>
#include <fcitx/inputcontextmanager.h>
#include <fcitx/inputmethodgroup.h>
#include <fcitx/inputmethodmanager.h>
#include <fcitx/inputpanel.h>
#include <fcitx/instance.h>
#include "src/hand_classifier.h"
#include "test_engine_helpers.h"
#include "testdir.h"

using namespace fcitx;

namespace {

constexpr uint64_t kUsecPerMs = 1'000;

uint64_t nowUsec() {
    timespec ts{};
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return static_cast<uint64_t>(ts.tv_sec) * 1'000'000 +
           static_cast<uint64_t>(ts.tv_nsec) / 1'000;
}

class MockFrontendInputContext final : public InputContext {
public:
    MockFrontendInputContext(InputContextManager &manager,
                             FocusGroup *focusGroup,
                             const std::string &frontendName,
                             const std::string &program = "mock")
        : InputContext(manager, program), frontendName_(frontendName) {
        created();
        setFocusGroup(focusGroup);
        focusIn();
    }

    ~MockFrontendInputContext() override {
        focusOut();
        destroy();
    }

    const char *frontend() const override { return frontendName_.c_str(); }

    bool sendKey(const Key &key, bool isRelease = false, int time = 0) {
        KeyEvent ev(this, key, isRelease, time);
        return keyEvent(ev);
    }

    void clearCommits() { commits.clear(); }

    std::vector<std::string> commits;
    std::string preedit;
    int forwardKeyCount = 0;

protected:
    void commitStringImpl(const std::string &text) override {
        commits.push_back(text);
    }

    void deleteSurroundingTextImpl(int /*offset*/,
                                   unsigned int /*size*/) override {}

    void forwardKeyImpl(const ForwardKeyEvent & /*key*/) override {
        ++forwardKeyCount;
    }

    void updatePreeditImpl() override {
        preedit = inputPanel().clientPreedit().toString();
    }

private:
    std::string frontendName_;
};

void configureEngine(Instance *instance, bool space, bool left, bool right,
                     bool alt = false, int lowercaseMs = 400,
                     int lowercaseMinMs = 0, const std::string &custom = "",
                     int customCode = kNoKeyCode) {
    auto *addon = instance->addonManager().addon("schnelle-umlaute", true);
    RawConfig config;
    config.setValueByPath("Delay/Lowercase", std::to_string(lowercaseMs));
    config.setValueByPath("Delay/Uppercase", "700");
    config.setValueByPath("Delay/LowercaseMin", std::to_string(lowercaseMinMs));
    config.setValueByPath("Delay/UppercaseMin", "0");
    config.setValueByPath("Leader/Space", space ? "True" : "False");
    config.setValueByPath("Leader/Left", left ? "True" : "False");
    config.setValueByPath("Leader/Right", right ? "True" : "False");
    config.setValueByPath("Leader/Up", "False");
    config.setValueByPath("Leader/Down", "False");
    config.setValueByPath("Leader/Alt", alt ? "True" : "False");
    config.setValueByPath("Leader/AltGr", "False");
    config.setValueByPath("Leader/Custom/CustomKeyEnabled",
                          custom.empty() ? "False" : "True");
    config.setValueByPath("Leader/Custom/CustomKey", custom);
    config.setValueByPath("Leader/Custom/CustomKeyCode",
                          std::to_string(customCode));
    config.setValueByPath("Leader/Custom/CustomKey2Enabled", "False");
    config.setValueByPath("AppFilter/Mode", "Disabled");
    addon->setConfig(config);
}

std::string joinCommits(const std::vector<std::string> &commits) {
    std::string out = "[";
    for (size_t i = 0; i < commits.size(); ++i) {
        if (i > 0)
            out += ", ";
        out += '"';
        out += commits[i];
        out += '"';
    }
    out += ']';
    return out;
}

void assertCommits(const std::vector<std::string> &actual,
                   const std::vector<std::string> &expected,
                   const char *label) {
    FCITX_ASSERT(actual == expected)
        << label << ": got " << joinCommits(actual) << ", expected "
        << joinCommits(expected);
}

void setupGroup(Instance *instance) {
    auto group = instance->inputMethodManager().currentGroup();
    group.inputMethodList().clear();
    group.inputMethodList().push_back(InputMethodGroupItem("keyboard-us"));
    group.inputMethodList().push_back(InputMethodGroupItem("schnelle-umlaute"));
    group.setDefaultInputMethod("");
    instance->inputMethodManager().setGroup(std::move(group));
}

void activateOn(Instance *instance, MockFrontendInputContext &ic) {
    instance->setCurrentInputMethod(&ic, "schnelle-umlaute", false);
    ic.clearCommits();
}

// Manages an asynchronous chain of steps on the fcitx5 event loop so deferred
// timers (e.g. scheduleSpaceCommit for issue #90) can fire between assertions
// without nesting event loops.
struct TestRunner {
    Instance *instance;
    std::vector<std::unique_ptr<EventSourceTime>> timers;
    std::unique_ptr<FocusGroup> focusGroup;
    std::unique_ptr<MockFrontendInputContext> ic;

    explicit TestRunner(Instance *inst)
        : instance(inst),
          focusGroup(std::make_unique<FocusGroup>(
              "mock", inst->inputContextManager())) {}

    void runAfterMs(uint64_t delayMs, std::function<void()> fn) {
        auto src = instance->eventLoop().addTimeEvent(
            CLOCK_MONOTONIC, nowUsec() + delayMs * kUsecPerMs, 0,
            [fn = std::move(fn)](EventSourceTime *, uint64_t) {
                fn();
                return false;
            });
        timers.push_back(std::move(src));
    }

    void finish() {
        ic.reset();
        focusGroup.reset();
        timers.clear();
        instance->exit();
    }

    void useFrontend(const std::string &frontendName) {
        ic.reset();
        ic = std::make_unique<MockFrontendInputContext>(
            instance->inputContextManager(), focusGroup.get(), frontendName);
        activateOn(instance, *ic);
    }
};

// Shared non-atomic verification used by both:
//   (a) xim on Cinnamon
//   (b) wayland_v2 on non-Cinnamon (sway)
void runNonAtomicSuite(const std::shared_ptr<TestRunner> &runner,
                       const std::string &frontendName, const char *suiteName) {
    Instance *instance = runner->instance;

    g_currentTest = 100;
    configureEngine(instance, false, true, true);
    setMappings(instance, {{"t", "\xcf\x84"}, {"a", "\xc3\xa4"}});
    runner->useFrontend(frontendName);
    FCITX_ASSERT(runner->ic->frontendName() == frontendName);

    // Rollover mapped 't' + unmapped 'u': commits {"t"} only, 'u' unconsumed.
    runner->ic->sendKey(Key(FcitxKey_t, KeyStates(), kCodeT), false);
    FCITX_ASSERT(getClientPreedit(instance) == "t");
    bool consumed =
        runner->ic->sendKey(Key(FcitxKey_u, KeyStates(), kCodeU), false);
    FCITX_ASSERT(!consumed) << suiteName
                            << ": unmapped 'u' must stay unconsumed";
    assertCommits(runner->ic->commits, {"t"}, suiteName);
    runner->ic->sendKey(Key(FcitxKey_t, KeyStates(), kCodeT), true);
    runner->ic->sendKey(Key(FcitxKey_u, KeyStates(), kCodeU), true);

    // Timeout-expired 'a' + Space: must emit TWO separate commits {"a", " "}
    // (preserving issue #90 deferred space commit).
    g_currentTest = 101;
    configureEngine(instance, true, false, false, false, 50, 0);
    setMappings(instance, {{"a", "\xc3\xa4"}});
    runner->ic->clearCommits();
    runner->ic->sendKey(Key(FcitxKey_a, KeyStates(), kCodeA), false);
    std::this_thread::sleep_for(std::chrono::milliseconds(70));
    consumed = runner->ic->sendKey(
        Key(FcitxKey_space, KeyStates(), kCodeSpace), false);
    FCITX_ASSERT(consumed) << suiteName << ": timeout Space must be consumed";
    // Immediately after keyEvent, only "a" is committed; " " is deferred.
    assertCommits(runner->ic->commits, {"a"}, "non-atomic before timer");

    runner->runAfterMs(20, [runner, suiteName]() {
        assertCommits(runner->ic->commits, {"a", " "},
                      "non-atomic deferred Space (#90)");
        runner->ic->sendKey(Key(FcitxKey_a, KeyStates(), kCodeA), true);
        runner->ic->sendKey(Key(FcitxKey_space, KeyStates(), kCodeSpace), true);
        FCITX_INFO() << "=== Non-atomic suite PASSED: " << suiteName << " ===";
        runner->finish();
    });
}

void runCinnamonSuite(const std::shared_ptr<TestRunner> &runner) {
    Instance *instance = runner->instance;

    // -------------------------------------------------------------------------
    // (c) Rollover on Cinnamon wayland_v2: t+u, e+Space (Space=False), a+,, a+.
    // -------------------------------------------------------------------------
    g_currentTest = 1;
    configureEngine(instance, false, true, true);
    setMappings(instance, {{"t", "\xcf\x84,\xcf\x91,\xce\xb8"},
                           {"e", "\xc9\x99,\xce\xb5"},
                           {"a", "\xce\xb1"}});
    runner->useFrontend("wayland_v2");
    FCITX_ASSERT(runner->ic->frontendName() == "wayland_v2");

    // t + u -> single atomic "tu", held 't' release consumed.
    runner->ic->sendKey(Key(FcitxKey_t, KeyStates(), kCodeT), false);
    FCITX_ASSERT(getClientPreedit(instance) == "t");
    bool consumed =
        runner->ic->sendKey(Key(FcitxKey_u, KeyStates(), kCodeU), false);
    FCITX_ASSERT(consumed) << "unmapped 'u' must be merged atomically";
    FCITX_ASSERT(getClientPreedit(instance).empty());
    assertCommits(runner->ic->commits, {"tu"}, "rollover t+u");
    bool relConsumed =
        runner->ic->sendKey(Key(FcitxKey_t, KeyStates(), kCodeT), true);
    FCITX_ASSERT(relConsumed) << "release of merged 't' must be consumed";
    runner->ic->sendKey(Key(FcitxKey_u, KeyStates(), kCodeU), true);
    assertCommits(runner->ic->commits, {"tu"}, "rollover t+u after release");

    // e + Space (Space=False) -> single atomic "e ".
    g_currentTest = 2;
    runner->ic->clearCommits();
    runner->ic->sendKey(Key(FcitxKey_e, KeyStates(), kCodeE), false);
    consumed = runner->ic->sendKey(
        Key(FcitxKey_space, KeyStates(), kCodeSpace), false);
    FCITX_ASSERT(consumed) << "Space must be merged atomically";
    assertCommits(runner->ic->commits, {"e "}, "rollover e+Space");
    relConsumed =
        runner->ic->sendKey(Key(FcitxKey_e, KeyStates(), kCodeE), true);
    FCITX_ASSERT(relConsumed) << "release of merged 'e' must be consumed";
    runner->ic->sendKey(Key(FcitxKey_space, KeyStates(), kCodeSpace), true);

    // a + ',' and a + '.' -> atomic "a," and "a.".
    g_currentTest = 3;
    runner->ic->clearCommits();
    runner->ic->sendKey(Key(FcitxKey_a, KeyStates(), kCodeA), false);
    consumed = runner->ic->sendKey(
        Key(FcitxKey_comma, KeyStates(), kCodeComma), false);
    FCITX_ASSERT(consumed);
    assertCommits(runner->ic->commits, {"a,"}, "rollover a+,");
    runner->ic->sendKey(Key(FcitxKey_a, KeyStates(), kCodeA), true);
    runner->ic->sendKey(Key(FcitxKey_comma, KeyStates(), kCodeComma), true);

    runner->ic->clearCommits();
    runner->ic->sendKey(Key(FcitxKey_a, KeyStates(), kCodeA), false);
    consumed = runner->ic->sendKey(
        Key(FcitxKey_period, KeyStates(), kCodePeriod), false);
    FCITX_ASSERT(consumed);
    assertCommits(runner->ic->commits, {"a."}, "rollover a+.");
    runner->ic->sendKey(Key(FcitxKey_a, KeyStates(), kCodeA), true);
    runner->ic->sendKey(Key(FcitxKey_period, KeyStates(), kCodePeriod), true);

    // -------------------------------------------------------------------------
    // (d) Min-hold Space AND min-hold printable non-Space custom leader 'f'.
    // -------------------------------------------------------------------------
    g_currentTest = 4;
    configureEngine(instance, true, false, false, false, 400, 200, "f", kCodeF);
    setMappings(instance, {{"a", "\xc3\xa4"}});
    runner->ic->clearCommits();

    runner->ic->sendKey(Key(FcitxKey_a, KeyStates(), kCodeA), false);
    consumed = runner->ic->sendKey(
        Key(FcitxKey_space, KeyStates(), kCodeSpace), false);
    FCITX_ASSERT(consumed) << "min-hold Space must be merged atomically";
    assertCommits(runner->ic->commits, {"a "}, "min-hold a+Space");
    relConsumed =
        runner->ic->sendKey(Key(FcitxKey_a, KeyStates(), kCodeA), true);
    FCITX_ASSERT(relConsumed);
    runner->ic->sendKey(Key(FcitxKey_space, KeyStates(), kCodeSpace), true);

    runner->ic->clearCommits();
    runner->ic->sendKey(Key(FcitxKey_a, KeyStates(), kCodeA), false);
    consumed =
        runner->ic->sendKey(Key(FcitxKey_f, KeyStates(), kCodeF), false);
    FCITX_ASSERT(consumed)
        << "min-hold printable custom leader 'f' must be merged atomically";
    FCITX_ASSERT(getClientPreedit(instance).empty());
    assertCommits(runner->ic->commits, {"af"}, "min-hold a+custom 'f'");
    relConsumed =
        runner->ic->sendKey(Key(FcitxKey_a, KeyStates(), kCodeA), true);
    FCITX_ASSERT(relConsumed) << "release of 'a' after min-hold merge consumed";
    runner->ic->sendKey(Key(FcitxKey_f, KeyStates(), kCodeF), true);

    // -------------------------------------------------------------------------
    // (e) Single-output Alt merge: hold 'a', press Alt, press Space -> {"ä "}.
    // -------------------------------------------------------------------------
    g_currentTest = 5;
    configureEngine(instance, true, false, false, true);
    setMappings(instance, {{"a", "\xc3\xa4"}});
    runner->ic->clearCommits();

    runner->ic->sendKey(Key(FcitxKey_a, KeyStates(), kCodeA), false);
    consumed =
        runner->ic->sendKey(Key(FcitxKey_Alt_L, KeyStates(), kCodeAltL), false);
    FCITX_ASSERT(consumed);
    FCITX_ASSERT(getClientPreedit(instance) == "\xc3\xa4");
    consumed = runner->ic->sendKey(
        Key(FcitxKey_space, KeyStates(), kCodeSpace), false);
    FCITX_ASSERT(consumed);
    FCITX_ASSERT(getClientPreedit(instance).empty());
    assertCommits(runner->ic->commits, {"\xc3\xa4 "},
                  "single-output Alt merge ä+Space");
    // Before releasing Alt_L, Alt+f must pass through as a normal shortcut.
    consumed =
        runner->ic->sendKey(Key(FcitxKey_f, KeyState::Alt, kCodeF), false);
    FCITX_ASSERT(!consumed)
        << "Alt+f after single-output Alt merge must pass through";
    assertCommits(runner->ic->commits, {"\xc3\xa4 "},
                  "Alt+f after single-output Alt merge");
    runner->ic->sendKey(Key(FcitxKey_f, KeyState::Alt, kCodeF), true);
    runner->ic->sendKey(Key(FcitxKey_a, KeyStates(), kCodeA), true);
    runner->ic->sendKey(Key(FcitxKey_Alt_L, KeyStates(), kCodeAltL), true);
    runner->ic->sendKey(Key(FcitxKey_space, KeyStates(), kCodeSpace), true);

    // -------------------------------------------------------------------------
    // (f) didAltBypass merge: hold 'a', press Alt, press Alt+v -> {"äv"}.
    // Warm baseCharByCode_[kCodeV] with an unmodified 'v' first (mirroring
    // normal typing / Test 85), because KeyEvent::normalize() turns an
    // unlearned Alt+v into Alt+V.
    // -------------------------------------------------------------------------
    g_currentTest = 6;
    configureEngine(instance, false, false, false, true);
    setMappings(instance, {{"a", "\xc3\xa4"}});
    runner->ic->sendKey(Key(FcitxKey_v, KeyStates(), kCodeV), false);
    runner->ic->sendKey(Key(FcitxKey_v, KeyStates(), kCodeV), true);
    runner->ic->clearCommits();

    runner->ic->sendKey(Key(FcitxKey_a, KeyStates(), kCodeA), false);
    consumed =
        runner->ic->sendKey(Key(FcitxKey_Alt_L, KeyStates(), kCodeAltL), false);
    FCITX_ASSERT(consumed);
    FCITX_ASSERT(getClientPreedit(instance) == "\xc3\xa4");
    consumed =
        runner->ic->sendKey(Key(FcitxKey_v, KeyState::Alt, kCodeV), false);
    FCITX_ASSERT(consumed) << "didAltBypass 'Alt+v' must be merged atomically";
    FCITX_ASSERT(getClientPreedit(instance).empty());
    assertCommits(runner->ic->commits, {"\xc3\xa4v"},
                  "didAltBypass merge ä+v");
    // Before releasing Alt_L, Alt+f must pass through as a normal shortcut.
    consumed =
        runner->ic->sendKey(Key(FcitxKey_f, KeyState::Alt, kCodeF), false);
    FCITX_ASSERT(!consumed)
        << "Alt+f after didAltBypass merge must pass through";
    assertCommits(runner->ic->commits, {"\xc3\xa4v"},
                  "Alt+f after didAltBypass merge");
    runner->ic->sendKey(Key(FcitxKey_f, KeyState::Alt, kCodeF), true);
    runner->ic->sendKey(Key(FcitxKey_a, KeyStates(), kCodeA), true);
    runner->ic->sendKey(Key(FcitxKey_Alt_L, KeyStates(), kCodeAltL), true);
    runner->ic->sendKey(Key(FcitxKey_v, KeyState::Alt, kCodeV), true);

    // -------------------------------------------------------------------------
    // (h) Shift / uppercase: Shift+A + rollover 'u' and Shift+U -> "Au", "AU".
    // -------------------------------------------------------------------------
    g_currentTest = 7;
    configureEngine(instance, false, true, true);
    setMappings(instance, {{"A", "\xc3\x84"}, {"a", "\xc3\xa4"}});
    runner->ic->clearCommits();

    runner->ic->sendKey(Key(FcitxKey_A, KeyState::Shift, kCodeA), false);
    FCITX_ASSERT(getClientPreedit(instance) == "A");
    consumed =
        runner->ic->sendKey(Key(FcitxKey_u, KeyStates(), kCodeU), false);
    FCITX_ASSERT(consumed);
    assertCommits(runner->ic->commits, {"Au"}, "Shift+A + u");
    runner->ic->sendKey(Key(FcitxKey_A, KeyState::Shift, kCodeA), true);
    runner->ic->sendKey(Key(FcitxKey_u, KeyStates(), kCodeU), true);

    runner->ic->clearCommits();
    runner->ic->sendKey(Key(FcitxKey_A, KeyState::Shift, kCodeA), false);
    FCITX_ASSERT(getClientPreedit(instance) == "A");
    consumed =
        runner->ic->sendKey(Key(FcitxKey_U, KeyState::Shift, kCodeU), false);
    FCITX_ASSERT(consumed);
    assertCommits(runner->ic->commits, {"AU"}, "Shift+A + Shift+U");
    runner->ic->sendKey(Key(FcitxKey_A, KeyState::Shift, kCodeA), true);
    runner->ic->sendKey(Key(FcitxKey_U, KeyState::Shift, kCodeU), true);

    // -------------------------------------------------------------------------
    // (i) Cycling + Space/',', non-printable/shortcut passthrough (Return,
    // BackSpace, Delete, Ctrl+c), mapped-to-mapped rollover (t+e), and DEL
    // (0x7F) excluded under didAltBypass.
    // -------------------------------------------------------------------------
    g_currentTest = 8;
    configureEngine(instance, false, true, true);
    setMappings(instance, {{"e", "\xc9\x99,\xce\xb5"}, {"a", "\xce\xb1"}});

    runner->ic->clearCommits();
    runner->ic->sendKey(Key(FcitxKey_e, KeyStates(), kCodeE), false);
    FCITX_ASSERT(runner->ic->sendKey(
        Key(FcitxKey_Right, KeyStates(), kCodeRight), false));
    FCITX_ASSERT(getClientPreedit(instance) == "\xc9\x99");
    FCITX_ASSERT(runner->ic->sendKey(
        Key(FcitxKey_space, KeyStates(), kCodeSpace), false));
    assertCommits(runner->ic->commits, {"\xc9\x99 "}, "cycling e->ə + Space");
    runner->ic->sendKey(Key(FcitxKey_e, KeyStates(), kCodeE), true);

    runner->ic->clearCommits();
    runner->ic->sendKey(Key(FcitxKey_e, KeyStates(), kCodeE), false);
    FCITX_ASSERT(
        runner->ic->sendKey(Key(FcitxKey_Left, KeyStates(), kCodeLeft), false));
    FCITX_ASSERT(runner->ic->sendKey(
        Key(FcitxKey_comma, KeyStates(), kCodeComma), false));
    assertCommits(runner->ic->commits, {"\xc9\x99,"}, "cycling e->ə + ,");
    runner->ic->sendKey(Key(FcitxKey_e, KeyStates(), kCodeE), true);

    // Non-printable and Ctrl shortcut passthrough.
    g_currentTest = 9;
    auto checkPassthrough = [&](const Key &k, const char *label) {
        runner->ic->clearCommits();
        runner->ic->sendKey(Key(FcitxKey_a, KeyStates(), kCodeA), false);
        bool c = runner->ic->sendKey(k, false);
        FCITX_ASSERT(!c) << label << ": must pass through unconsumed";
        assertCommits(runner->ic->commits, {"a"}, label);
        runner->ic->sendKey(Key(FcitxKey_a, KeyStates(), kCodeA), true);
    };
    checkPassthrough(Key(FcitxKey_Return, KeyStates(), kCodeReturn), "Return");
    checkPassthrough(Key(FcitxKey_BackSpace, KeyStates(), kCodeBackSpace),
                     "BackSpace");
    checkPassthrough(Key(FcitxKey_Delete, KeyStates(), kCodeDelete), "Delete");
    checkPassthrough(Key(FcitxKey_c, KeyState::Ctrl, kCodeC), "Ctrl+c");

    // Mapped-to-mapped rollover (t+e).
    g_currentTest = 10;
    setMappings(instance, {{"t", "\xcf\x84"}, {"e", "\xc9\x99"}});
    runner->ic->clearCommits();
    runner->ic->sendKey(Key(FcitxKey_t, KeyStates(), kCodeT), false);
    consumed = runner->ic->sendKey(Key(FcitxKey_e, KeyStates(), kCodeE), false);
    FCITX_ASSERT(consumed);
    assertCommits(runner->ic->commits, {"t"}, "mapped t+e commits t only");
    FCITX_ASSERT(getClientPreedit(instance) == "e");
    runner->ic->sendKey(Key(FcitxKey_e, KeyStates(), kCodeE), true);
    assertCommits(runner->ic->commits, {"t", "e"}, "mapped e released");
    runner->ic->sendKey(Key(FcitxKey_t, KeyStates(), kCodeT), true);

    // DEL (0x7F) excluded under didAltBypass (must not merge or commit DEL).
    g_currentTest = 11;
    configureEngine(instance, false, false, false, true);
    setMappings(instance, {{"a", "\xc3\xa4"}});
    runner->ic->clearCommits();
    runner->ic->sendKey(Key(FcitxKey_a, KeyStates(), kCodeA), false);
    FCITX_ASSERT(runner->ic->sendKey(
        Key(FcitxKey_Alt_L, KeyStates(), kCodeAltL), false));
    consumed = runner->ic->sendKey(
        Key(FcitxKey_Delete, KeyState::Alt, kCodeDelete), false);
    FCITX_ASSERT(!consumed) << "Alt+Delete (0x7F) must pass through unconsumed";
    assertCommits(runner->ic->commits, {"\xc3\xa4"},
                  "didAltBypass DEL excluded");
    runner->ic->sendKey(Key(FcitxKey_a, KeyStates(), kCodeA), true);
    runner->ic->sendKey(Key(FcitxKey_Alt_L, KeyStates(), kCodeAltL), true);

    // -------------------------------------------------------------------------
    // (g) Timeout-expired Space, unmapped 'u' (with armCommittedFromWaiting),
    // and mapped 'e' after timeout (never merged as "te").
    // -------------------------------------------------------------------------
    g_currentTest = 12;
    configureEngine(instance, true, false, false, false, 50, 0);
    setMappings(instance,
                {{"a", "\xc3\xa4"}, {"t", "\xcf\x84"}, {"e", "\xc9\x99"}});

    // Timeout-expired Space.
    runner->ic->clearCommits();
    runner->ic->sendKey(Key(FcitxKey_a, KeyStates(), kCodeA), false);
    std::this_thread::sleep_for(std::chrono::milliseconds(70));
    consumed = runner->ic->sendKey(
        Key(FcitxKey_space, KeyStates(), kCodeSpace), false);
    FCITX_ASSERT(consumed);
    assertCommits(runner->ic->commits, {"a "}, "timeout a+Space");
    relConsumed =
        runner->ic->sendKey(Key(FcitxKey_a, KeyStates(), kCodeA), true);
    FCITX_ASSERT(relConsumed)
        << "timeout a+Space held-key release must be consumed";
    runner->ic->sendKey(Key(FcitxKey_space, KeyStates(), kCodeSpace), true);

    // Timeout-expired unmapped 'u' with armCommittedFromWaiting() verified.
    runner->ic->clearCommits();
    runner->ic->sendKey(Key(FcitxKey_a, KeyStates(), kCodeA), false);
    std::this_thread::sleep_for(std::chrono::milliseconds(70));
    consumed =
        runner->ic->sendKey(Key(FcitxKey_u, KeyStates(), kCodeU), false);
    FCITX_ASSERT(consumed);
    assertCommits(runner->ic->commits, {"au"}, "timeout a+u");
    relConsumed =
        runner->ic->sendKey(Key(FcitxKey_a, KeyStates(), kCodeA), true);
    FCITX_ASSERT(relConsumed)
        << "timeout a+u held-key release must be consumed";
    runner->ic->sendKey(Key(FcitxKey_u, KeyStates(), kCodeU), true);

    // Timeout-expired 'a' + Ctrl+c: must commit {"a"} only (not merged) and
    // let Ctrl+c pass through unconsumed.
    runner->ic->clearCommits();
    runner->ic->sendKey(Key(FcitxKey_a, KeyStates(), kCodeA), false);
    std::this_thread::sleep_for(std::chrono::milliseconds(70));
    consumed =
        runner->ic->sendKey(Key(FcitxKey_c, KeyState::Ctrl, kCodeC), false);
    FCITX_ASSERT(!consumed) << "Ctrl+c after timeout must pass through";
    assertCommits(runner->ic->commits, {"a"}, "timeout a + Ctrl+c");
    FCITX_ASSERT(getClientPreedit(instance).empty());
    runner->ic->sendKey(Key(FcitxKey_a, KeyStates(), kCodeA), true);

    // Mapped key after timeout: 't' expires, then mapped 'e' commits {"t"}
    // alone and enters preedit "e" (never merges "te").
    runner->ic->clearCommits();
    runner->ic->sendKey(Key(FcitxKey_t, KeyStates(), kCodeT), false);
    std::this_thread::sleep_for(std::chrono::milliseconds(70));
    consumed = runner->ic->sendKey(Key(FcitxKey_e, KeyStates(), kCodeE), false);
    FCITX_ASSERT(consumed);
    assertCommits(runner->ic->commits, {"t"}, "timeout t + mapped e");
    FCITX_ASSERT(getClientPreedit(instance) == "e")
        << "mapped 'e' after timeout must enter preedit";
    runner->ic->sendKey(Key(FcitxKey_e, KeyStates(), kCodeE), true);
    assertCommits(runner->ic->commits, {"t", "e"}, "timeout mapped e release");
    runner->ic->sendKey(Key(FcitxKey_t, KeyStates(), kCodeT), true);

    // -------------------------------------------------------------------------
    // (a) Frontend gate check: xim on Cinnamon must NOT merge.
    // -------------------------------------------------------------------------
    runner->runAfterMs(20, [runner]() {
        // Confirm no stray deferred commit fired after the timeout tests.
        assertCommits(runner->ic->commits, {"t", "e"},
                      "no stray deferred commit");
        FCITX_INFO()
            << "=== Cinnamon wayland_v2 atomic-commit tests PASSED ===";
        runNonAtomicSuite(runner, "xim", "xim-on-cinnamon");
    });
}

} // namespace

int main(int argc, char **argv) {
    if (argc != 2) {
        std::fprintf(stderr, "Usage: %s <cinnamon|non-cinnamon>\n",
                     argc > 0 ? argv[0] : "testwaylandv2");
        return 2;
    }
    const bool isCinnamonMode = std::strcmp(argv[1], "cinnamon") == 0;
    const bool isNonCinnamonMode = std::strcmp(argv[1], "non-cinnamon") == 0;
    if (!isCinnamonMode && !isNonCinnamonMode) {
        std::fprintf(stderr,
                     "Invalid mode '%s' (expected cinnamon|non-cinnamon)\n",
                     argv[1]);
        return 2;
    }

    std::signal(SIGABRT, crashHandler);
    std::signal(SIGSEGV, crashHandler);
    setupTestingEnvironment(TESTING_BINARY_DIR, {"."}, {"tests"});

    char arg0[] = "testwaylandv2";
    char arg1[] = "--disable=all";
    char arg2[] = "--enable=testfrontend,testim,keyboard,schnelle-umlaute";
    char *fcitxArgv[] = {arg0, arg1, arg2};
    Log::setLogRule("default=5");
    Instance instance(FCITX_ARRAY_SIZE(fcitxArgv), fcitxArgv);
    instance.addonManager().registerDefaultLoader(nullptr);

    auto runner = std::make_shared<TestRunner>(&instance);
    EventDispatcher dispatcher;
    dispatcher.attach(&instance.eventLoop());
    dispatcher.schedule([runner, isCinnamonMode]() {
        auto *addon =
            runner->instance->addonManager().addon("schnelle-umlaute", true);
        FCITX_ASSERT(addon) << "Addon schnelle-umlaute not loaded";
        setupGroup(runner->instance);
        if (isCinnamonMode) {
            runCinnamonSuite(runner);
        } else {
            // (b) Cinnamon-only gate check: wayland_v2 on sway must NOT merge.
            runNonAtomicSuite(runner, "wayland_v2", "wayland_v2-on-sway");
        }
    });
    instance.exec();
    return 0;
}
