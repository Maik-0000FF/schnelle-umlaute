#ifndef SCHNELLE_UMLAUTE_COMMIT_STRATEGY_H
#define SCHNELLE_UMLAUTE_COMMIT_STRATEGY_H

// Pure helpers that decide whether a pending preedit/cycling value and a
// following printable key should be delivered as one atomic commitString().
//
// On Cinnamon 6.8's muffin compositor (Wayland input-method-v2 /
// text-input-v3), zwp_text_input_v3.done() is deferred to a main-loop idle
// callback while zwp_virtual_keyboard_v1 key re-injection dispatches
// wl_keyboard.key immediately. Splitting a pending commit and the following key
// across either (a) commitString + raw passthrough, or (b) two commitString
// calls in the same .done() cycle, causes out-of-order characters or dropped
// letters. Merging printable keys into a single commitString avoids both
// hazards on Cinnamon wayland_v2 without changing behavior on other
// compositors or X11/XIM/DBus frontends (preserving issue #90).
//
// Limitation: non-printable keys (Enter, Backspace, and arrow keys) cannot be
// represented as commitString text, so they are still delivered separately via
// virtual-keyboard re-injection and can overtake pending text on muffin 6.8.
//
// Kept header-only and fcitx5-free so it is directly unit-testable.

#include <string_view>
#include "session_env.h"

namespace fcitx {

// True only for Cinnamon on the Wayland input-method-v2 frontend, where
// muffin 6.8 defers zwp_text_input_v3.done() while virtual-keyboard key
// forwarding dispatches immediately.
inline bool isAtomicCommitFrontend(std::string_view frontendName,
                                   bool isCinnamon) {
    return isCinnamon && frontendName == "wayland_v2";
}

// True for non-empty UTF-8 text representing printable character input
// (including ASCII Space 0x20, excluding C0 control bytes 0x00..0x1F and DEL
// 0x7F).
inline bool isPrintableCommitChar(std::string_view text) {
    if (text.empty())
        return false;
    if (text.size() > 1)
        return true;
    const auto byte = static_cast<unsigned char>(text[0]);
    return byte >= 0x20 && byte != 0x7f;
}

// True when a pending gesture output and a non-modifier printable key should
// be emitted together via a single atomic commitString(pending + keyChar).
inline bool shouldMergePendingWithKey(bool atomicFrontend, bool hasPending,
                                      bool hasModifiers,
                                      std::string_view keyChar) {
    return atomicFrontend && hasPending && !hasModifiers &&
           isPrintableCommitChar(keyChar);
}

} // namespace fcitx

#endif
