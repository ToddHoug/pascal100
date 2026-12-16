#pragma once
//
// A SERIAL MOUSE AS ONE WINDOW SEES IT (Display::MouseEvent, host/mouse_stream.h). The SDL back
// end owns one of these per window and does only what it says: send an event, grab the pointer,
// let it go. Everything here is plain arithmetic and state, so the tests drive it without a
// screen (tests/test_mouse.cpp).
//
// THE MOTION IS IN PICTURE PIXELS. The host reports motion in window points, and the window
// shows the board's picture scaled: a whole multiple, a fractional size after a drag,
// letterboxed, with the crt stretch on its height. pictureScale() undoes all of that, so a sweep
// across the picture sends as many counts as the picture has pixels -- 1024 for a 1024-wide
// picture, whatever size the window is. A guest driver that moves its pointer one pixel a count
// then follows the host pointer. The part of a count not yet sent waits for the next motion.
//
// TWO WAYS TO HOLD THE MOUSE, chosen by the line's `capture` option:
//
//   - capture off (the default): an event counts while the window has focus and the host
//     pointer is inside it (Display::mouseCounts). When it stops counting -- the pointer left,
//     or the focus went -- the line hears `leave` and lets go of any button held.
//
//   - capture on, as an emulator of a PC does it: nothing moves the guest's mouse until a click
//     in the window GRABS the pointer (the host hides it, holds it in the window, and reports
//     motion without limit). That click is the host's, not the guest's: neither its press nor
//     its release is sent. Ctrl+Alt lets go, and so does the window losing focus (another
//     window, the guest stopping); a button held then is let go with `leave`. A pointer that
//     leaves the window while it is grabbed is ignored: a grabbed pointer does not leave.
//
//     ONLY A MOUSE WITH POWER IS GRABBED. A Microsoft or Logitech mouse is powered by the
//     guest (RTS and DTR); until the guest's driver turns it on, nothing reads the mouse, and a
//     grab would hide the pointer over a picture that shows none. So a click then only focuses
//     the window. When the guest turns the mouse off while the pointer is held (a GSX driver
//     does at Close Workstation), the window lets go by itself (update()), and the next grab
//     needs a new click. A Mouse Systems mouse has its own power: always grabbed.
//
//     THE OPERATOR IS TOLD, three ways, because a hidden pointer with no word of how to get it
//     back is a trap: a banner over the picture for a few seconds (kBanner), a line on the
//     terminal at the grab and at the release (grabNotice, releaseNotice), and the title,
//     which starts with the release chord while the pointer is held (title()) -- at the front,
//     because a desktop cuts a long title from the end.
#include "host/display.h"

#include <algorithm>
#include <cstdint>
#include <string>

namespace altair {

// How many picture pixels one window point is worth, on each axis.
struct PictureScale {
    float x = 1.0f, y = 1.0f;
};

// The window is winW x winH points. It shows a logical frame of the picture (picW wide, painted
// hDisp high -- picH, or taller with the crt stretch) plus `border` logical pixels of bezel on
// every side, scaled uniformly to fit and letterboxed (SDL_LOGICAL_PRESENTATION_LETTERBOX). One
// logical pixel is then s points; across, a picture pixel is one logical pixel, and down it is
// hDisp / picH of them. 1:1 when anything is not known yet.
inline PictureScale pictureScale(int winW, int winH, int picW, int picH, int hDisp, int border) {
    if (winW <= 0 || winH <= 0 || picW <= 0 || picH <= 0 || hDisp <= 0 || border < 0) return {};
    const double logW = picW + 2.0 * border, logH = hDisp + 2.0 * border;
    const double s    = std::min((double)winW / logW, (double)winH / logH);
    if (s <= 0) return {};
    return {(float)(1.0 / s), (float)((double)picH / (double)hDisp / s)};
}

class WindowMouse {
public:
    // What the window does after a step: send `ev` to the line, grab the pointer (relative mouse
    // mode), or let it go. At most one of grab and letGo.
    struct Out {
        bool               send = false;
        Display::MouseEvent ev;
        bool               grab  = false;
        bool               letGo = false;
    };

    // Host motion of xrel, yrel window points. `counts` is Display::mouseCounts for this event
    // (not asked while the pointer is grabbed); `capture` is the line's option.
    Out motion(bool counts, bool capture, float xrel, float yrel, PictureScale s) {
        if (!captured_) {
            if (capture) return (in_ || buttons_) ? leave(false) : Out{};  // capture just came on
            if (!counts) return in_ ? leave(false) : Out{};
        }
        in_ = true;
        fracX_ += xrel * s.x;
        fracY_ += yrel * s.y;
        Out o;
        o.ev.dx = (int)fracX_;  // toward zero; the rest waits for the next motion
        o.ev.dy = (int)fracY_;
        fracX_ -= (float)o.ev.dx;
        fracY_ -= (float)o.ev.dy;
        o.ev.buttons = buttons_;
        o.send       = o.ev.dx || o.ev.dy;
        return o;
    }

    // A button (kMouseLeft, kMouseRight or kMouseMiddle) went down or up. `powered`: the line's
    // mouse has power (MouseStream::powered); without it a click grabs nothing.
    Out button(bool counts, bool capture, uint8_t bit, bool down, bool powered = true) {
        if (captured_) {
            if (!down && (swallow_ & bit)) {  // the release of the click that grabbed
                swallow_ &= (uint8_t)~bit;
                return {};
            }
            return press(bit, down);
        }
        if (capture) {
            if (!down || !counts || !powered) return {};  // unpowered: the click only focuses
            // The grabbing click: the host's, so neither its press nor its release is sent.
            Out o    = (in_ || buttons_) ? leave(false) : Out{};
            captured_ = true;
            in_       = true;
            swallow_ |= bit;
            o.grab    = true;
            return o;
        }
        if (!counts) {
            // Outside the window: the host's click. A button let go out here was let go of
            // already, when the pointer left.
            Out o = in_ ? leave(false) : Out{};
            buttons_ &= (uint8_t)~bit;
            return o;
        }
        in_ = true;
        return press(bit, down);
    }

    // The pointer left the window. Ignored while it is grabbed.
    Out pointerLeft() { return captured_ ? Out{} : leave(false); }
    // The window lost focus (or the guest stopped): let go of everything.
    Out focusLost() { return leave(true); }
    // Ctrl+Alt: let go, if the pointer is grabbed.
    Out release() { return captured_ ? leave(true) : Out{}; }
    // The line as it is now: a grabbed pointer is let go when the line's capture was turned
    // off, or the guest turned the mouse off. Asked every turn of the event loop.
    Out update(bool capture, bool powered) {
        return captured_ && (!capture || !powered) ? leave(true) : Out{};
    }

    bool    captured() const { return captured_; }
    uint8_t buttons() const { return buttons_; }

    // Ctrl+Alt: both held, from the modifier state of a key event (SDL_KMOD_CTRL/ALT).
    static bool releaseChord(bool ctrl, bool alt) { return ctrl && alt; }
    // The window's title: while the pointer is grabbed, the release chord comes FIRST, where
    // a desktop that shortens a long title still shows it.
    static std::string title(const std::string& base, bool captured) {
        return captured ? "[Ctrl+Alt releases mouse] " + base : base;
    }
    // Drawn over the picture for kBannerMs when the pointer is grabbed.
    static constexpr const char* kBanner   = "Mouse captured -- Ctrl+Alt releases";
    static constexpr int         kBannerMs = 3000;
    // A line on the terminal at the grab and at the release. `window` is the board's label.
    static std::string grabNotice(const std::string& window) {
        return "pascal100: the " + window +
               " window holds the mouse pointer. Ctrl+Alt releases it.";
    }
    static std::string releaseNotice(const std::string& window) {
        return "pascal100: the " + window + " window let go of the mouse pointer.";
    }

private:
    Out press(uint8_t bit, bool down) {
        if (down) buttons_ |= bit;
        else buttons_ &= (uint8_t)~bit;
        Out o;
        o.send       = true;
        o.ev.buttons = buttons_;
        return o;
    }
    Out leave(bool ungrab) {
        Out o;
        if (in_ || buttons_) {
            o.send     = true;
            o.ev.leave = true;
        }
        if (ungrab && captured_) {
            o.letGo   = true;
            captured_ = false;
        }
        in_      = false;
        buttons_ = 0;
        swallow_ = 0;
        fracX_ = fracY_ = 0.0f;
        return o;
    }

    uint8_t buttons_  = 0;      // held while the window had the mouse
    bool    in_       = false;  // the window has the mouse (pointer inside, or grabbed)
    bool    captured_ = false;  // the pointer is grabbed
    uint8_t swallow_  = 0;      // the button whose release is the grabbing click's
    float   fracX_ = 0.0f, fracY_ = 0.0f;  // the part of a count not yet sent
};

} // namespace altair
