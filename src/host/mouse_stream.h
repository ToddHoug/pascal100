#pragma once
//
// `mouse` -- a serial mouse of the period on the far end of a serial unit (DESIGN.md 7.1).
//
// WHAT IT IS. An endpoint, like `console` or `serial:/dev/ttyUSB0`: the board does not know it
// is there. The guest reads the packets of a Microsoft, Logitech or Mouse Systems serial mouse
// through its own driver, the same bytes a real mouse sends down a real cable. The motion and
// the buttons come from two places:
//
//   - a pascal100 WINDOW that the line names (`window=pcv0`, `window=if4lo:user2`), while the
//     window has focus and the host pointer is inside it (host/display.h, src/main.cpp). The
//     motion is in the picture's own pixels, whatever size the window is (host/window_mouse.h);
//   - with `capture=on`, a window only while it holds the pointer: a click in it grabs the
//     pointer, and Ctrl+Alt or the window losing focus lets go (host/window_mouse.h);
//   - the operator or an AI agent: the MOUSE monitor command and the MCP `mouse` tool.
//
// WHAT IT DOES ON THE CABLE, and nothing more:
//   - A Microsoft or Logitech mouse takes its power from RTS and DTR. With either one off it
//     sends nothing and forgets its motion.
//   - When RTS goes off and on (DTR on), it sends its ident: `M`, or `M3` for a Logitech.
//   - It adds up the motion while a packet is on the wire, and sends the next packet when the
//     guest has read the last one. Each packet carries at most -128..127 on each axis; the rest
//     waits for the next packet. Each button change is a packet of its own.
//   - It has no receiver. What the guest writes goes nowhere.
//
// THE FRAME. A real mouse sends 1200 baud, 7N1 (Microsoft, Logitech) or 8N1 (Mouse Systems).
// On a unit set to another rate the guest gets bad characters. This endpoint sends NOTHING
// then, and says why once through drainLog() -- it does not make up the bad characters. The
// stop bits do not matter: a receiver checks only the first one.
//
// A WINDOW FEEDS ONE LINE. The newest line that names a window takes it from an older one (so
// a CONFIG LOAD, which builds the new line before it destroys the old, moves the window and
// does not refuse it). At run time, enableWindow() refuses a window that another line has.
#include "host/stream.h"

#include <cstdint>
#include <memory>
#include <set>
#include <string>
#include <vector>

namespace altair {

class Board;

enum class MouseProtocol { Microsoft, Logitech, MouseSystems };

// The buttons, as a mask.
constexpr uint8_t kMouseLeft   = 0x01;
constexpr uint8_t kMouseRight  = 0x02;
constexpr uint8_t kMouseMiddle = 0x04;

const char* mouseProtocolName(MouseProtocol p);

// One packet. dx, dy are already in -128..127; +dy is DOWN (as the host gives it). `prev` is
// the button mask of the last packet: a Logitech mouse sends a fourth byte 00 when the middle
// button comes up.
std::string encodeMousePacket(MouseProtocol p, int dx, int dy, uint8_t buttons, uint8_t prev);

// THE NAME OF A WINDOW, from the owner the display reports (host/display.h): a board's own
// window is that board ("pcv0"), and a terminal window is the unit whose line it is
// ("if4lo:user2"). Empty for a window that is neither. A board's owner is the board object
// itself (`acquire(this, ...)`), compared as its most-derived address.
std::string windowNameFor(const std::vector<std::unique_ptr<Board>>& boards, const void* owner);

class MouseStream : public ByteStream {
public:
    // `spec` is the part after "mouse", empty or "?protocol=...&window=...&capture=on". False
    // + err on a bad option.
    static bool parse(const std::string& query, MouseProtocol& proto,
                      std::vector<std::string>& windows, bool& capture, std::string& err);

    MouseStream(MouseProtocol proto, std::vector<std::string> windows, bool capture = false);
    ~MouseStream() override;
    MouseStream(const MouseStream&)            = delete;
    MouseStream& operator=(const MouseStream&) = delete;

    // ---- ByteStream ----
    std::string doDescribe() const override;
    size_t      read(uint8_t* buf, size_t n) override;
    size_t      doWrite(const uint8_t*, size_t n) override { return n; }  // no receiver
    bool        readable() const override { return pos_ < rx_.size(); }
    bool        writable() const override { return true; }
    size_t      rxPending() const override { return rx_.size() - pos_; }
    void        setControl(const LineControl& c) override;
    bool        setParams(const LineParams& p, std::string& err) override;
    void        pump() override { refill(); }
    std::vector<std::string> drainLog() override;

    // ---- input, from a window or from the agent ----
    void move(int dx, int dy);
    void setButtons(uint8_t mask);  // the whole mask, as a window reports it
    void press(uint8_t mask) { setButtons(lastButtons() | mask); }
    void release(uint8_t mask) { setButtons(lastButtons() & (uint8_t)~mask); }
    void click(uint8_t mask) {
        press(mask);
        release(mask);
    }

    // ---- windows ----
    const std::vector<std::string>& windows() const { return windows_; }
    // False + err when `on` and another live line has the window.
    bool enableWindow(const std::string& win, bool on, std::string& err);

    // The line that has `win`, or null. Names compare without case.
    static MouseStream* forWindow(const std::string& win);
    static bool         claimsWindow(const std::string& win) { return forWindow(win) != nullptr; }
    // From a window: motion and the whole button mask. False when no line has the window.
    static bool routeWindow(const std::string& win, int dx, int dy, uint8_t buttons);
    // The pointer left the window, or the window lost focus: let go of any button held.
    static void leaveWindow(const std::string& win);

    // ---- capture ----
    // capture=on: a window moves this mouse only while it holds the pointer (host/
    // window_mouse.h). Off (the default): while the pointer is inside it.
    bool capture() const { return capture_; }
    void setCapture(bool on) {
        capture_ = on;
        showAs("");
    }
    // Does the line that has `win` want the window to capture the pointer? False when no line
    // has it.
    static bool capturesWindow(const std::string& win) {
        const MouseStream* m = forWindow(win);
        return m && m->capture_;
    }

    // ---- state, for MOUSE and the MCP tool ----
    MouseProtocol protocol() const { return proto_; }
    bool          powered() const;
    bool          frameOk() const;
    std::string   frameText() const;   // the unit's frame, "1200 7N1"
    std::string   wantedFrame() const; // the protocol's frame
    int           pendingDx() const { return dx_; }
    int           pendingDy() const { return dy_; }
    uint8_t       buttons() const { return lastButtons(); }
    // MOUSE <id>:<u> with no verb, and the MCP tool's reply: one line for each fact.
    std::string stateText() const;
    // "L", "R", "M" or a mix ("LR"), any case. False + err on anything else.
    static bool parseButtons(const std::string& s, uint8_t& mask, std::string& err);
    static std::string buttonsText(uint8_t mask);  // "LR", or "none"

private:
    uint8_t lastButtons() const { return queue_.empty() ? sent_ : queue_.back(); }
    void    forget();  // drop motion, queued buttons and bytes not yet read
    void    refill();  // build the next packet if the wire is free
    void    reportFrame();

    MouseProtocol            proto_;
    std::vector<std::string> windows_;
    bool                     capture_ = false;
    LineControl              ctl_;
    LineParams               params_;
    std::string              rx_;
    size_t                   pos_  = 0;
    int                      dx_   = 0, dy_ = 0;
    std::vector<uint8_t>     queue_;  // button masks not yet sent, oldest first
    uint8_t                  sent_ = 0;
    std::string              reported_;  // the frame last reported as wrong
    std::vector<std::string> log_;

    static std::set<MouseStream*> s_live;
};

} // namespace altair
