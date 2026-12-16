#include "host/mouse_stream.h"

#include "core/board.h"
#include "host/stream_peel.h"
#include "host/terminal/stream.h"

#include <algorithm>
#include <cctype>

namespace altair {

std::set<MouseStream*> MouseStream::s_live;

namespace {

bool sameName(const std::string& a, const std::string& b) {
    if (a.size() != b.size()) return false;
    for (size_t i = 0; i < a.size(); ++i)
        if (std::tolower((unsigned char)a[i]) != std::tolower((unsigned char)b[i])) return false;
    return true;
}

int clamp8(int v) { return std::clamp(v, -128, 127); }

} // namespace

const char* mouseProtocolName(MouseProtocol p) {
    switch (p) {
    case MouseProtocol::Microsoft:    return "microsoft";
    case MouseProtocol::Logitech:     return "logitech";
    case MouseProtocol::MouseSystems: return "mousesystems";
    }
    return "microsoft";
}

// THE PACKETS.
//
// Microsoft (and Logitech), 7 data bits. Bit 6 is set only in the first byte, so a driver
// that joins the stream in the middle finds the start of the next packet:
//   byte 1: 1 L R Y7 Y6 X7 X6
//   byte 2: 0 X5..X0
//   byte 3: 0 Y5..Y0
// X and Y are 8-bit two's complement; +Y is down. A Logitech mouse adds a fourth byte, 20h,
// while the middle button is down, and a fourth byte 00h on the packet where it comes up.
//
// Mouse Systems, 8 data bits, five bytes:
//   byte 1: 1 0 0 0 0 /L /M /R   (the buttons are 0 when pressed)
//   byte 2, 3: X1, Y1   byte 4, 5: X2, Y2   (two motion samples; +Y is UP)
// All the motion goes in the first sample, and the second is zero.
std::string encodeMousePacket(MouseProtocol p, int dx, int dy, uint8_t buttons, uint8_t prev) {
    std::string out;
    if (p == MouseProtocol::MouseSystems) {
        uint8_t b = 0x87;
        if (buttons & kMouseLeft) b &= (uint8_t)~0x04;
        if (buttons & kMouseMiddle) b &= (uint8_t)~0x02;
        if (buttons & kMouseRight) b &= (uint8_t)~0x01;
        out += (char)b;
        out += (char)(uint8_t)(int8_t)clamp8(dx);
        out += (char)(uint8_t)(int8_t)clamp8(-dy);
        out += (char)0;
        out += (char)0;
        return out;
    }
    const uint8_t x  = (uint8_t)(int8_t)clamp8(dx);
    const uint8_t y  = (uint8_t)(int8_t)clamp8(dy);
    uint8_t       b1 = 0x40;
    if (buttons & kMouseLeft) b1 |= 0x20;
    if (buttons & kMouseRight) b1 |= 0x10;
    b1 |= (uint8_t)((y >> 4) & 0x0C);
    b1 |= (uint8_t)((x >> 6) & 0x03);
    out += (char)b1;
    out += (char)(x & 0x3F);
    out += (char)(y & 0x3F);
    if (p == MouseProtocol::Logitech) {
        if (buttons & kMouseMiddle) out += (char)0x20;
        else if (prev & kMouseMiddle) out += (char)0x00;
    }
    return out;
}

bool MouseStream::parse(const std::string& query, MouseProtocol& proto,
                        std::vector<std::string>& windows, bool& capture, std::string& err) {
    proto   = MouseProtocol::Microsoft;
    capture = false;
    windows.clear();
    if (query.empty()) return true;
    if (query[0] != '?') {
        err = "mouse takes options after '?': mouse?protocol=microsoft&window=pcv0";
        return false;
    }
    size_t start = 1;
    while (start <= query.size()) {
        size_t      amp = query.find('&', start);
        std::string opt = query.substr(start, amp == std::string::npos ? std::string::npos
                                                                       : amp - start);
        if (!opt.empty()) {
            size_t      eq  = opt.find('=');
            std::string key = opt.substr(0, eq);
            std::string val = eq == std::string::npos ? "" : opt.substr(eq + 1);
            if (key == "protocol") {
                if (val == "microsoft") proto = MouseProtocol::Microsoft;
                else if (val == "logitech") proto = MouseProtocol::Logitech;
                else if (val == "mousesystems") proto = MouseProtocol::MouseSystems;
                else {
                    err = "mouse: protocol is microsoft, logitech or mousesystems, not '" + val +
                          "'";
                    return false;
                }
            } else if (key == "window") {
                if (val.empty()) {
                    err = "mouse: window= needs a board id (pcv0) or a unit (if4lo:user2)";
                    return false;
                }
                bool dup = false;
                for (const auto& w : windows) dup = dup || sameName(w, val);
                if (!dup) windows.push_back(val);
            } else if (key == "capture") {
                if (val == "on") capture = true;
                else if (val == "off") capture = false;
                else {
                    err = "mouse: capture is on or off, not '" + val + "'";
                    return false;
                }
            } else {
                err = "mouse: unknown option '" + key + "' (protocol, window, capture)";
                return false;
            }
        }
        if (amp == std::string::npos) break;
        start = amp + 1;
    }
    return true;
}

MouseStream::MouseStream(MouseProtocol proto, std::vector<std::string> windows, bool capture)
    : proto_(proto), windows_(std::move(windows)), capture_(capture) {
    // The newest line that names a window takes it (see the header).
    for (MouseStream* other : s_live)
        for (const auto& w : windows_) {
            auto& ow = other->windows_;
            ow.erase(std::remove_if(ow.begin(), ow.end(),
                                    [&](const std::string& x) { return sameName(x, w); }),
                     ow.end());
            other->showAs("");
        }
    s_live.insert(this);
}

MouseStream::~MouseStream() { s_live.erase(this); }

std::string MouseStream::doDescribe() const {
    std::string s = "mouse";
    char        sep = '?';
    if (proto_ != MouseProtocol::Microsoft) {
        s += sep;
        s += std::string("protocol=") + mouseProtocolName(proto_);
        sep = '&';
    }
    for (const auto& w : windows_) {
        s += sep;
        s += "window=" + w;
        sep = '&';
    }
    if (capture_) {
        s += sep;
        s += "capture=on";
    }
    return s;
}

size_t MouseStream::read(uint8_t* buf, size_t n) {
    size_t k = 0;
    while (k < n && pos_ < rx_.size()) buf[k++] = (uint8_t)rx_[pos_++];
    if (pos_ >= rx_.size()) {
        rx_.clear();
        pos_ = 0;
        refill();
    }
    return k;
}

bool MouseStream::powered() const {
    return proto_ == MouseProtocol::MouseSystems || (ctl_.rts && ctl_.dtr);
}

void MouseStream::forget() {
    rx_.clear();
    pos_ = 0;
    dx_ = dy_ = 0;
    queue_.clear();
}

void MouseStream::setControl(const LineControl& c) {
    const bool wasPowered = powered();
    const bool rtsRose    = c.rts && !ctl_.rts;
    ctl_                  = c;
    if (proto_ == MouseProtocol::MouseSystems) return;  // its own power; no ident
    if (!powered()) {
        // No power: the mouse is off. It sends nothing and remembers nothing.
        forget();
        sent_ = 0;
        return;
    }
    if (rtsRose || !wasPowered) {
        // Power came on, or RTS went off and on: the mouse resets and says what it is.
        forget();
        sent_ = 0;
        if (frameOk()) rx_ = proto_ == MouseProtocol::Logitech ? "M3" : "M";
        else reportFrame();
    }
}

void MouseStream::reportFrame() {
    // Nothing goes on the wire. Say so once for each wrong frame.
    const std::string f = frameText();
    if (f == reported_) return;
    reported_        = f;
    const char* name = proto_ == MouseProtocol::MouseSystems ? "A Mouse Systems mouse"
                       : proto_ == MouseProtocol::Logitech   ? "A Logitech mouse"
                                                             : "A Microsoft mouse";
    log_.push_back("mouse: the unit is set to " + f + ". " + name + " sends " + wantedFrame() +
                   ", so the mouse sends nothing.");
}

bool MouseStream::setParams(const LineParams& p, std::string& err) {
    (void)err;
    params_    = p;
    // The 2651 is programmed in two writes (MR1, then MR2), so a frame between the two is not
    // an error yet. Nothing is reported here; refill() reports when there is a byte to send.
    return true;
}

bool MouseStream::frameOk() const {
    const int bits = proto_ == MouseProtocol::MouseSystems ? 8 : 7;
    return params_.baud == 1200 && params_.dataBits == bits &&
           params_.parity == LineParity::None;
}

std::string MouseStream::frameText() const {
    std::string s = std::to_string(params_.baud) + " " + std::to_string(params_.dataBits);
    s += params_.parity == LineParity::None ? "N" : params_.parity == LineParity::Even ? "E" : "O";
    s += std::to_string(params_.stopBits);
    return s;
}

std::string MouseStream::wantedFrame() const {
    return proto_ == MouseProtocol::MouseSystems ? "1200 8N1" : "1200 7N1";
}

void MouseStream::refill() {
    if (pos_ < rx_.size() || !powered()) return;
    if (queue_.empty() && dx_ == 0 && dy_ == 0) return;
    if (!frameOk()) {
        reportFrame();
        sent_ = lastButtons();
        forget();
        return;
    }
    reported_.clear();
    uint8_t mask = sent_;
    if (!queue_.empty()) {
        mask = queue_.front();
        queue_.erase(queue_.begin());
    }
    const int cx = clamp8(dx_), cy = clamp8(dy_);
    dx_ -= cx;
    dy_ -= cy;
    rx_   = encodeMousePacket(proto_, cx, cy, mask, sent_);
    pos_  = 0;
    sent_ = mask;
}

std::vector<std::string> MouseStream::drainLog() {
    auto out = std::move(log_);
    log_.clear();
    return out;
}

void MouseStream::move(int dx, int dy) {
    if (!powered()) return;  // a mouse with no power does not count
    // Keep the sum in range: a host that sends a huge jump must not overflow an int.
    dx_ = std::clamp(dx_ + dx, -1000000, 1000000);
    dy_ = std::clamp(dy_ + dy, -1000000, 1000000);
    refill();
}

void MouseStream::setButtons(uint8_t mask) {
    mask &= (uint8_t)(kMouseLeft | kMouseRight | kMouseMiddle);
    if (!powered() || mask == lastButtons()) return;
    queue_.push_back(mask);
    refill();
}

bool MouseStream::enableWindow(const std::string& win, bool on, std::string& err) {
    auto mine = std::find_if(windows_.begin(), windows_.end(),
                             [&](const std::string& x) { return sameName(x, win); });
    if (!on) {
        if (mine != windows_.end()) windows_.erase(mine);
        showAs("");
        return true;
    }
    if (mine != windows_.end()) return true;
    if (MouseStream* other = forWindow(win); other && other != this) {
        err = "window " + win + " already feeds another mouse line (" + other->describe() +
              "). Turn it off there first.";
        return false;
    }
    windows_.push_back(win);
    showAs("");
    return true;
}

MouseStream* MouseStream::forWindow(const std::string& win) {
    if (win.empty()) return nullptr;
    for (MouseStream* m : s_live)
        for (const auto& w : m->windows_)
            if (sameName(w, win)) return m;
    return nullptr;
}

bool MouseStream::routeWindow(const std::string& win, int dx, int dy, uint8_t buttons) {
    MouseStream* m = forWindow(win);
    if (!m) return false;
    if (dx || dy) m->move(dx, dy);
    m->setButtons(buttons);
    return true;
}

void MouseStream::leaveWindow(const std::string& win) {
    if (MouseStream* m = forWindow(win)) m->setButtons(0);
}

bool MouseStream::parseButtons(const std::string& s, uint8_t& mask, std::string& err) {
    mask = 0;
    for (char c : s) {
        switch (std::toupper((unsigned char)c)) {
        case 'L': mask |= kMouseLeft; break;
        case 'R': mask |= kMouseRight; break;
        case 'M': mask |= kMouseMiddle; break;
        default:
            err = "a button is L, R or M, or a mix of them such as LR -- not '" + s + "'";
            return false;
        }
    }
    if (!mask) {
        err = "name a button: L, R or M";
        return false;
    }
    return true;
}

std::string MouseStream::buttonsText(uint8_t mask) {
    std::string s;
    if (mask & kMouseLeft) s += 'L';
    if (mask & kMouseRight) s += 'R';
    if (mask & kMouseMiddle) s += 'M';
    return s.empty() ? "none" : s;
}

std::string MouseStream::stateText() const {
    std::string s = "protocol  " + std::string(mouseProtocolName(proto_)) + "\n";
    s += "windows   ";
    if (windows_.empty()) s += "none (MOUSE and the MCP tool move it)";
    for (size_t i = 0; i < windows_.size(); ++i) s += (i ? ", " : "") + windows_[i];
    s += "\ncapture   ";
    s += capture_ ? "on (a click in a window grabs the pointer; Ctrl+Alt lets go)"
                  : "off (a window moves it while the pointer is inside)";
    s += "\npower     ";
    if (proto_ == MouseProtocol::MouseSystems) s += "on (a Mouse Systems mouse has its own)";
    else if (powered()) s += "on (RTS and DTR are on)";
    else s += "off (the guest has not turned on both RTS and DTR)";
    s += "\nframe     " + frameText();
    s += frameOk() ? " (correct)" : " (wrong: the mouse sends " + wantedFrame() + ")";
    s += "\npending   dx " + std::to_string(dx_) + ", dy " + std::to_string(dy_) + ", " +
         std::to_string(rx_.size() - pos_) + " bytes not read";
    s += "\nbuttons   " + buttonsText(lastButtons()) + "\n";
    return s;
}

std::string windowNameFor(const std::vector<std::unique_ptr<Board>>& boards, const void* owner) {
    if (!owner) return {};
    for (const auto& b : boards) {
        if (dynamic_cast<const void*>(b.get()) == owner) return b->id;
        for (const auto& u : b->units()) {
            if (u.kind != UnitKind::Serial) continue;
            if ((const void*)innerAs<TerminalStream>(b->unitStream(u.name)) == owner)
                return b->id + ":" + u.name;
        }
    }
    return {};
}

} // namespace altair
