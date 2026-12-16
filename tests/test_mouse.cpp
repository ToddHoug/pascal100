#include "test.h"

#include "core/machine.h"
#include "config/toml.h"
#include "host/display.h"
#include "host/endpoint.h"
#include "host/stream_peel.h"
#include "host/terminal/vt100.h"
#include "host/terminal/stream.h"
#include "host/mouse_stream.h"
#include "host/window_mouse.h"

#include <cmath>
#include <cstdlib>
#include <memory>
#include <string>

using namespace altair;

namespace {

LineParams frame(long long baud, int bits) {
    LineParams p;
    p.baud     = baud;
    p.dataBits = bits;
    p.stopBits = 1;
    p.parity   = LineParity::None;
    return p;
}

// A mouse the guest has set up: 1200 baud, its frame, RTS and DTR on. The ident is read and
// dropped, so the next read is a packet.
std::unique_ptr<MouseStream> ready(MouseProtocol proto = MouseProtocol::Microsoft,
                                   std::vector<std::string> windows = {}) {
    auto        m = std::make_unique<MouseStream>(proto, std::move(windows));
    std::string err;
    m->setParams(frame(1200, proto == MouseProtocol::MouseSystems ? 8 : 7), err);
    LineControl c;
    c.rts = c.dtr = true;
    m->setControl(c);
    uint8_t buf[8];
    while (m->readable()) m->read(buf, sizeof buf);
    return m;
}

// One packet (or the ident): the bytes up to the next start of a packet. The stream puts the
// next packet on the wire as soon as the last byte of one is read, as a real mouse does, so
// "everything readable" would be every packet.
std::string take(MouseStream& m) {
    std::string out;
    uint8_t     b = 0;
    while (m.readable()) {
        const size_t left = m.rxPending();
        if (m.read(&b, 1) != 1) break;
        out += (char)b;
        if (left == 1) break;  // that was the last byte of this packet
    }
    return out;
}

std::string bytes(std::initializer_list<int> v) {
    std::string s;
    for (int b : v) s += (char)(uint8_t)b;
    return s;
}

} // namespace

void test_mouse() {
    SECTION("mouse -- the Microsoft packet");
    {
        CHECK(encodeMousePacket(MouseProtocol::Microsoft, 0, 0, 0, 0) == bytes({0x40, 0, 0}),
              "no motion, no buttons: 40 00 00");
        CHECK(encodeMousePacket(MouseProtocol::Microsoft, 0, 0, kMouseLeft, 0) ==
                  bytes({0x60, 0, 0}),
              "the left button is bit 5 of the first byte");
        CHECK(encodeMousePacket(MouseProtocol::Microsoft, 0, 0, kMouseRight, 0) ==
                  bytes({0x50, 0, 0}),
              "the right button is bit 4");
        CHECK(encodeMousePacket(MouseProtocol::Microsoft, 10, 5, 0, 0) == bytes({0x40, 10, 5}),
              "small motion is all in bytes 2 and 3");
        // -1 = FF: X7 X6 = 11, Y7 Y6 = 11, low six bits 3F.
        CHECK(encodeMousePacket(MouseProtocol::Microsoft, -1, -1, 0, 0) ==
                  bytes({0x4F, 0x3F, 0x3F}),
              "-1, -1: the high bits go into the first byte");
        CHECK(encodeMousePacket(MouseProtocol::Microsoft, 300, -300, 0, 0) ==
                  encodeMousePacket(MouseProtocol::Microsoft, 127, -128, 0, 0),
              "motion is clamped to -128..127");
        CHECK(encodeMousePacket(MouseProtocol::Microsoft, 0, 0, kMouseMiddle, 0) ==
                  bytes({0x40, 0, 0}),
              "a Microsoft mouse has no middle button");
    }

    SECTION("mouse -- the Logitech and Mouse Systems packets");
    {
        CHECK(encodeMousePacket(MouseProtocol::Logitech, 0, 0, kMouseMiddle, 0) ==
                  bytes({0x40, 0, 0, 0x20}),
              "Logitech: a fourth byte 20 while the middle button is down");
        CHECK(encodeMousePacket(MouseProtocol::Logitech, 0, 0, 0, kMouseMiddle) ==
                  bytes({0x40, 0, 0, 0x00}),
              "Logitech: a fourth byte 00 when it comes up");
        CHECK(encodeMousePacket(MouseProtocol::Logitech, 0, 0, 0, 0) == bytes({0x40, 0, 0}),
              "Logitech: three bytes otherwise");
        CHECK(encodeMousePacket(MouseProtocol::MouseSystems, 0, 0, 0, 0) ==
                  bytes({0x87, 0, 0, 0, 0}),
              "Mouse Systems: 87 with no buttons (they are active low)");
        CHECK(encodeMousePacket(MouseProtocol::MouseSystems, 3, 4,
                                kMouseLeft | kMouseRight | kMouseMiddle, 0) ==
                  bytes({0x80, 3, 0xFC, 0, 0}),
              "Mouse Systems: all buttons 80, and +Y is UP (down 4 is FC)");
    }

    SECTION("mouse -- power, the ident and RTS");
    {
        MouseStream m(MouseProtocol::Microsoft, {});
        std::string err;
        m.setParams(frame(1200, 7), err);
        m.move(5, 5);
        CHECK(!m.readable() && m.pendingDx() == 0, "no power: no bytes, and no motion kept");
        LineControl c;
        c.dtr = true;
        m.setControl(c);
        CHECK(!m.readable() && !m.powered(), "DTR alone is not power");
        c.rts = true;
        m.setControl(c);
        CHECK(take(m) == "M", "RTS and DTR on: the mouse says M");
        m.setControl(c);
        CHECK(!m.readable(), "the same lines again: no second ident");
        c.rts = false;
        m.setControl(c);
        c.rts = true;
        m.setControl(c);
        CHECK(take(m) == "M", "RTS off and on: M again");

        MouseStream lg(MouseProtocol::Logitech, {});
        lg.setParams(frame(1200, 7), err);
        lg.setControl(c);
        CHECK(take(lg) == "M3", "a Logitech mouse says M3");

        MouseStream ms(MouseProtocol::MouseSystems, {});
        ms.setParams(frame(1200, 8), err);
        ms.setControl(c);
        CHECK(!ms.readable(), "a Mouse Systems mouse has no ident");
        ms.setControl(LineControl{});
        ms.move(1, 0);
        CHECK(take(ms).size() == 5, "and it sends with RTS and DTR off: it has its own power");
    }

    SECTION("mouse -- motion is added up while a packet is on the wire");
    {
        auto m = ready();
        m->move(3, 0);
        m->move(4, 0);  // the first packet is still unread
        m->move(0, 2);
        CHECK(take(*m) == bytes({0x40, 3, 0}), "the first packet: 3, 0");
        CHECK(take(*m) == bytes({0x40, 4, 2}), "then the sum of the rest: 4, 2");
        CHECK(!m->readable(), "then nothing");

        m->move(200, -300);
        CHECK(take(*m) == encodeMousePacket(MouseProtocol::Microsoft, 127, -128, 0, 0),
              "a big move: the first packet is clamped");
        CHECK(take(*m) == encodeMousePacket(MouseProtocol::Microsoft, 73, -128, 0, 0),
              "the remainder follows");
        CHECK(take(*m) == encodeMousePacket(MouseProtocol::Microsoft, 0, -44, 0, 0),
              "until it is all sent");
        CHECK(!m->readable(), "and then nothing");
    }

    SECTION("mouse -- buttons: each change is a packet");
    {
        auto m = ready();
        m->click(kMouseLeft);
        CHECK(take(*m) == bytes({0x60, 0, 0}), "a click: down");
        CHECK(take(*m) == bytes({0x40, 0, 0}), "then up");
        CHECK(!m->readable(), "two packets, no more");
        m->press(kMouseRight);
        m->move(2, 0);  // the press is on the wire already
        CHECK(take(*m) == bytes({0x50, 0, 0}), "the press goes out at once");
        CHECK(take(*m) == bytes({0x50, 2, 0}), "then motion with the button held");
        m->setButtons(kMouseRight);
        CHECK(!m->readable(), "the same mask again is no change");
        m->release(kMouseRight);
        CHECK(take(*m) == bytes({0x40, 0, 0}), "release");
    }

    SECTION("mouse -- a wrong frame sends nothing, and says so once");
    {
        MouseStream m(MouseProtocol::Microsoft, {});
        std::string err;
        CHECK(m.setParams(frame(9600, 8), err), "setParams never refuses (the 2651 sets MR1, then MR2)");
        LineControl c;
        c.rts = c.dtr = true;
        m.setControl(c);
        CHECK(!m.readable(), "no ident on a 9600 8N1 line");
        m.move(1, 1);
        CHECK(!m.readable(), "no packet either");
        auto log = m.drainLog();
        CHECK(log.size() == 1 && log[0].find("9600 8N1") != std::string::npos &&
                  log[0].find("1200 7N1") != std::string::npos,
              "one line names both frames");
        m.move(1, 1);
        CHECK(m.drainLog().empty(), "the same wrong frame is not reported again");
        m.setParams(frame(1200, 7), err);
        m.move(1, 1);
        CHECK(take(m) == bytes({0x40, 1, 1}), "the right frame: packets flow");
        m.setParams(frame(1200, 8), err);
        m.move(1, 1);
        CHECK(m.drainLog().size() == 1, "a new wrong frame is reported");
    }

    SECTION("mouse -- the guest's writes go nowhere");
    {
        auto    m = ready();
        uint8_t b[3] = {1, 2, 3};
        CHECK(m->write(b, 3) == 3 && !m->readable(), "written, gone, nothing echoed");
    }

    SECTION("mouse -- the endpoint grammar");
    {
        std::string err;
        auto        s = resolveEndpoint("mouse", err);
        auto*       m = dynamic_cast<MouseStream*>(s.get());
        CHECK(m && m->protocol() == MouseProtocol::Microsoft && m->windows().empty(),
              "bare mouse: Microsoft, no window");
        CHECK(s && s->describe() == "mouse", "describe() is the spec");
        s.reset();
        s = resolveEndpoint("MOUSE?Protocol=LOGITECH&window=pcv0&window=if4lo:user2", err);
        m = dynamic_cast<MouseStream*>(s.get());
        CHECK(m && m->protocol() == MouseProtocol::Logitech && m->windows().size() == 2,
              "options in any case, two windows");
        s.reset();
        s = resolveEndpoint("mouse?protocol=serial", err);
        CHECK(!s && err.find("microsoft") != std::string::npos, "a bad protocol is refused");
        s = resolveEndpoint("mouse?colour=red", err);
        CHECK(!s && err.find("unknown option") != std::string::npos, "an unknown option is refused");
        s = resolveEndpoint("mouse?window=", err);
        CHECK(!s, "an empty window is refused");

        s = resolveEndpoint("mouse?window=cad0&capture=on", err);
        m = dynamic_cast<MouseStream*>(s.get());
        CHECK(m && m->capture() && s->describe() == "mouse?window=cad0&capture=on",
              "capture=on is kept, and describe() gives it last");
        s.reset();
        s = resolveEndpoint("mouse?capture=ON", err);
        m = dynamic_cast<MouseStream*>(s.get());
        CHECK(m && m->capture() && s->describe() == "mouse?capture=on", "capture in any case");
        s.reset();
        s = resolveEndpoint("mouse?capture=off&window=cad0", err);
        m = dynamic_cast<MouseStream*>(s.get());
        CHECK(m && !m->capture() && s->describe() == "mouse?window=cad0",
              "capture=off is the default, and describe() leaves it out");
        s.reset();
        s = resolveEndpoint("mouse?capture=yes", err);
        CHECK(!s && err.find("on or off") != std::string::npos, "a bad capture is refused");
    }

    SECTION("mouse -- capture: the line's option, by window");
    {
        auto m = ready(MouseProtocol::Microsoft, {"cad0"});
        CHECK(!MouseStream::capturesWindow("cad0"), "off by default");
        m->setCapture(true);
        CHECK(MouseStream::capturesWindow("CAD0") && m->describe() == "mouse?window=cad0&capture=on",
              "CAPTURE ON: the window captures, and describe() follows");
        CHECK(m->stateText().find("capture   on") != std::string::npos, "MOUSE shows it");
        CHECK(!MouseStream::capturesWindow("pcv0"), "a window no line has does not");
        m->setCapture(false);
        CHECK(!MouseStream::capturesWindow("cad0") && m->describe() == "mouse?window=cad0",
              "CAPTURE OFF");
    }

    SECTION("mouse -- windows: each one on its own, and one line per window");
    {
        auto        a = ready(MouseProtocol::Microsoft, {"pcv0"});
        std::string err;
        CHECK(MouseStream::forWindow("PCV0") == a.get(), "a window name has no case");
        CHECK(MouseStream::routeWindow("pcv0", 4, 0, 0) && take(*a) == bytes({0x40, 4, 0}),
              "motion from pcv0 reaches the line");
        CHECK(!MouseStream::routeWindow("if4lo:user2", 4, 0, 0), "another window reaches nothing");

        CHECK(a->enableWindow("if4lo:user2", true, err), "a second window turned on");
        CHECK(MouseStream::routeWindow("if4lo:user2", 1, 0, 0) && take(*a) == bytes({0x40, 1, 0}),
              "and it moves the mouse");
        CHECK(a->describe() == "mouse?window=pcv0&window=if4lo:user2", "describe() follows");
        CHECK(a->enableWindow("pcv0", false, err), "pcv0 turned off");
        CHECK(!MouseStream::routeWindow("pcv0", 1, 0, 0), "pcv0 moves nothing now");
        CHECK(MouseStream::claimsWindow("if4lo:user2"), "the other window still does");
        CHECK(a->describe() == "mouse?window=if4lo:user2", "describe() follows again");

        auto b = ready(MouseProtocol::Microsoft, {});
        CHECK(!b->enableWindow("if4lo:user2", true, err) &&
                  err.find("another mouse line") != std::string::npos,
              "a window that another line has is refused at run time");
        CHECK(b->enableWindow("pcv0", true, err), "a free window is not");

        auto c = ready(MouseProtocol::Microsoft, {"pcv0"});
        CHECK(MouseStream::forWindow("pcv0") == c.get(),
              "a NEW line that names a window takes it (CONFIG LOAD builds the new line first)");
        CHECK(b->windows().empty() && b->describe() == "mouse", "and the old line lets it go");
    }

    SECTION("mouse -- leaving the window lets go of the buttons");
    {
        auto m = ready(MouseProtocol::Microsoft, {"pcv0"});
        MouseStream::routeWindow("pcv0", 0, 0, kMouseLeft);
        CHECK(take(*m) == bytes({0x60, 0, 0}), "pressed in the window");
        MouseStream::leaveWindow("pcv0");
        CHECK(take(*m) == bytes({0x40, 0, 0}), "the pointer left: released");
        MouseStream::leaveWindow("pcv0");
        CHECK(!m->readable(), "leaving again with no button down sends nothing");
    }

    SECTION("mouse -- a window counts only with focus and the pointer inside it");
    {
        CHECK(Display::mouseCounts(true, true, 10, 10, 640, 400), "focus, pointer inside: counts");
        CHECK(!Display::mouseCounts(false, true, 10, 10, 640, 400), "no focus: the host's");
        CHECK(!Display::mouseCounts(true, false, 10, 10, 640, 400), "pointer in another window");
        CHECK(!Display::mouseCounts(true, true, -1, 10, 640, 400) &&
                  !Display::mouseCounts(true, true, 10, 400, 640, 400),
              "a drag out of the window (SDL still reports it): the host's");
    }

    SECTION("mouse -- motion is in picture pixels, whatever size the window is");
    {
        // A cadzilla picture, 1024x768, with a 1-pixel bezel, in windows of many sizes. The
        // window is the letterbox fit of the picture plus bezel (1026x770) at scale s.
        for (double s : {1.0, 0.75, 1.3, 1.5, 2.0}) {
            const int          ww = (int)std::lround(1026 * s), wh = (int)std::lround(770 * s);
            const PictureScale ps = pictureScale(ww, wh, 1024, 768, 768, 1);
            WindowMouse        wm;
            int                sumX = 0, sumY = 0;
            // Sweep across the picture's width in host motions of 0.5, 1 and 3 points.
            const double pts  = 1024 * (double)ww / 1026;
            double       left = pts;
            int          step = 0;
            while (left > 1e-6) {
                const double d = std::min(left, step % 3 == 0 ? 0.5 : step % 3 == 1 ? 1.0 : 3.0);
                left -= d;
                ++step;
                auto o = wm.motion(true, false, (float)d, 0.0f, ps);
                sumX += o.ev.dx;
            }
            // And down its height in steps of 2 points.
            for (double down = 768 * (double)wh / 770; down > 1e-6; down -= 2)
                sumY += wm.motion(true, false, 0.0f, (float)std::min(2.0, down), ps).ev.dy;
            CHECK(std::abs(sumX - 1024) <= 1 && std::abs(sumY - 768) <= 1,
                  ("a sweep across a window at " + std::to_string(s) +
                   "x sends the picture's 1024 x 768 counts")
                      .c_str());
        }

        // A window letterboxed: wider than the picture's aspect. The height decides the scale.
        const PictureScale wide = pictureScale(2000, 770, 1024, 768, 768, 1);
        CHECK(std::fabs(wide.x - 1.0f) < 1e-4 && std::fabs(wide.y - 1.0f) < 1e-4,
              "letterboxed: the bars do not change the scale");
        // The crt stretch: a 640x200 picture painted 480 high. Down, a picture pixel is 2.4
        // logical pixels, so the 480 points of a 1x window are 200 counts.
        const PictureScale crt = pictureScale(642, 482, 640, 200, 480, 1);
        CHECK(std::fabs(crt.x - 1.0f) < 1e-4 && std::fabs(crt.y * 480 - 200) < 1e-2,
              "the crt stretch is undone on the height");
        const PictureScale none = pictureScale(0, 0, 0, 0, 0, 0);
        CHECK(none.x == 1.0f && none.y == 1.0f, "nothing drawn yet: 1:1");

        // The remainder is kept: at 2x, one point is half a count.
        WindowMouse        wm;
        const PictureScale half{0.5f, 0.5f};
        CHECK(!wm.motion(true, false, 1.0f, 0.0f, half).send, "half a count: nothing yet");
        auto o = wm.motion(true, false, 1.0f, 0.0f, half);
        CHECK(o.send && o.ev.dx == 1, "the second half makes a count");
        CHECK(!wm.motion(true, false, -1.0f, 0.0f, half).send &&
                  wm.motion(true, false, -1.0f, 0.0f, half).ev.dx == -1,
              "the same to the left");
        wm.pointerLeft();
        wm.motion(true, false, 1.0f, 0.0f, half);
        CHECK(!wm.motion(true, false, 0.0f, 0.0f, half).send,
              "leaving the window forgets the remainder");
    }

    SECTION("mouse -- a window without capture: in and out freely, as before");
    {
        WindowMouse        wm;
        const PictureScale one;
        auto o = wm.motion(true, false, 3.0f, 0.0f, one);
        CHECK(o.send && o.ev.dx == 3 && !o.grab, "motion inside the window is sent, no grab");
        o = wm.button(true, false, kMouseLeft, true);
        CHECK(o.send && o.ev.buttons == kMouseLeft, "a click inside is the guest's");
        o = wm.motion(false, false, 1.0f, 0.0f, one);
        CHECK(o.send && o.ev.leave && wm.buttons() == 0, "dragged out: leave, buttons let go");
        CHECK(!wm.motion(false, false, 1.0f, 0.0f, one).send, "outside: nothing");
        o = wm.button(false, false, kMouseLeft, false);
        CHECK(!o.send, "the release outside is the host's");
        CHECK(!wm.release().send && !wm.captured(), "Ctrl+Alt does nothing with no grab");
    }

    SECTION("mouse -- capture: a click grabs, Ctrl+Alt or focus lets go");
    {
        WindowMouse        wm;
        const PictureScale one;
        CHECK(!wm.motion(true, true, 5.0f, 0.0f, one).send,
              "capture on, not grabbed: the pointer over the window moves nothing");
        CHECK(!wm.button(false, true, kMouseLeft, true).grab,
              "a click that does not count (no focus) does not grab");
        auto o = wm.button(true, true, kMouseLeft, true);
        CHECK(o.grab && !o.send && wm.captured(), "a click in the window grabs, and is not sent");
        CHECK(!wm.button(true, true, kMouseLeft, false).send, "nor is its release");
        o = wm.motion(false, true, 7.0f, -2.0f, one);  // counts is not asked while grabbed
        CHECK(o.send && o.ev.dx == 7 && o.ev.dy == -2, "grabbed: motion is sent");
        CHECK(!wm.pointerLeft().send && wm.captured(), "a grabbed pointer does not leave");
        o = wm.button(true, true, kMouseRight, true);
        CHECK(o.send && o.ev.buttons == kMouseRight && !o.grab, "grabbed: the next click is the guest's");
        CHECK(!WindowMouse::releaseChord(true, false) && !WindowMouse::releaseChord(false, true) &&
                  WindowMouse::releaseChord(true, true),
              "the release chord is Ctrl and Alt together");
        o = wm.release();
        CHECK(o.letGo && o.send && o.ev.leave && !wm.captured() && wm.buttons() == 0,
              "Ctrl+Alt lets go, and the held button is released");
        CHECK(!wm.motion(true, true, 1.0f, 0.0f, one).send, "let go: nothing moves it again");
        CHECK(!wm.release().letGo, "Ctrl+Alt again does nothing");

        wm.button(true, true, kMouseLeft, true);
        wm.button(true, true, kMouseLeft, false);
        o = wm.button(true, true, kMouseMiddle, true);
        CHECK(wm.captured() && o.send && o.ev.buttons == kMouseMiddle, "grabbed again, middle held");
        o = wm.focusLost();
        CHECK(o.letGo && o.send && o.ev.leave && !wm.captured() && wm.buttons() == 0,
              "the window losing focus lets go and releases the buttons");
        CHECK(!wm.focusLost().send, "losing it again sends nothing");

        // The grabbing click's release comes after a Ctrl+Alt: not the guest's either.
        wm.button(true, true, kMouseLeft, true);
        wm.release();
        CHECK(!wm.button(true, true, kMouseLeft, false).send,
              "a release after letting go, with capture on, is the host's");

        // Capture turned on while the pointer is in the window with a button down.
        WindowMouse w2;
        w2.button(true, false, kMouseLeft, true);
        o = w2.motion(true, true, 1.0f, 0.0f, one);
        CHECK(o.send && o.ev.leave && w2.buttons() == 0,
              "capture just came on: the window lets go until it is clicked");
    }

    SECTION("mouse -- capture: only a powered mouse is grabbed");
    {
        WindowMouse        wm;
        const PictureScale one;
        auto o = wm.button(true, true, kMouseLeft, true, false);
        CHECK(!o.grab && !o.send && !wm.captured(),
              "the guest has not turned the mouse on: a click only focuses the window");
        CHECK(!wm.button(true, true, kMouseLeft, false, false).send, "nor is its release sent");
        CHECK(!wm.motion(true, true, 4.0f, 0.0f, one).send, "and motion moves nothing");
        o = wm.button(true, true, kMouseLeft, true, true);
        CHECK(o.grab && wm.captured(), "powered: the click grabs");
        wm.button(true, true, kMouseLeft, false, true);
        CHECK(!wm.update(true, true).letGo && wm.captured(), "still powered, still wanted: held");
        o = wm.button(true, true, kMouseRight, true, true);
        CHECK(o.send && wm.buttons() == kMouseRight, "the right button held");
        o = wm.update(true, false);
        CHECK(o.letGo && o.send && o.ev.leave && !wm.captured() && wm.buttons() == 0,
              "the guest turns the mouse off: the window lets go, and the button is released");
        CHECK(!wm.update(true, true).grab && !wm.captured(),
              "power back on does not grab again by itself");
        CHECK(wm.button(true, true, kMouseLeft, true, true).grab, "a new click does");
        o = wm.update(false, true);
        CHECK(o.letGo && !wm.captured(), "capture turned off at the monitor: let go");
        CHECK(!wm.update(false, false).send, "nothing grabbed: update does nothing");

        // The line's power, as the window asks for it (src/main.cpp): RTS and DTR both on.
        MouseStream m(MouseProtocol::Microsoft, {"cad0"}, true);
        CHECK(!m.powered(), "a new Microsoft mouse has no power");
        LineControl c;
        c.rts = c.dtr = true;
        m.setControl(c);
        CHECK(m.powered(), "RTS and DTR on: powered, so a click grabs");
        c.dtr = false;
        m.setControl(c);
        CHECK(!m.powered(), "DTR off: not powered, so a grab lets go");
        MouseStream ms(MouseProtocol::MouseSystems, {}, true);
        CHECK(ms.powered(), "a Mouse Systems mouse is always powered: grabbed as before");
    }

    SECTION("mouse -- capture: the operator is told how to let go");
    {
        const std::string base = "pascal100 -- cadzilla86-cpm -- cad0";
        CHECK(WindowMouse::title(base, false) == base, "not grabbed: the title as it was");
        const std::string held = WindowMouse::title(base, true);
        CHECK(held.rfind("[Ctrl+Alt releases mouse] ", 0) == 0 &&
                  held.substr(held.size() - base.size()) == base,
              "grabbed: the release chord FIRST, where a shortened title keeps it");
        CHECK(std::string(WindowMouse::kBanner).find("Ctrl+Alt") != std::string::npos &&
                  WindowMouse::kBannerMs > 0,
              "the banner names the chord, for a few seconds");
        CHECK(WindowMouse::grabNotice("cad0").find("cad0") != std::string::npos &&
                  WindowMouse::grabNotice("cad0").find("Ctrl+Alt") != std::string::npos,
              "the terminal line at the grab names the window and the chord");
        CHECK(WindowMouse::releaseNotice("cad0").find("let go") != std::string::npos,
              "and a line at the release");
    }

    SECTION("mouse -- capture=on goes through CONFIG SAVE and back");
    {
        Machine     m;
        std::string err;
        const char* toml = R"(
[machine]
name = "mousecap"

[[board]]
type  = "interfacer4"
id    = "if4"
users = "0-3"

  [board.unit.user1]
  connect = "mouse?window=if4:user2&capture=on"
)";
        CHECK(loadTomlText(toml, "mousecap", m, err), "a machine with a capturing mouse loads");
        Board* b = m.find("if4");
        if (!b) return;
        auto* ms = innerAs<MouseStream>(b->unitStream("user1"));
        CHECK(ms && ms->capture(), "the line has capture on");
        const std::string out = saveTomlText(m);
        CHECK(out.find("mouse?window=if4:user2&capture=on") != std::string::npos,
              "CONFIG SAVE writes capture=on");
        Machine m2;
        CHECK(loadTomlText(out, "mousecap2", m2, err), "and the saved file loads");
        Board* b2 = m2.find("if4");
        auto*  ms2 = b2 ? innerAs<MouseStream>(b2->unitStream("user1")) : nullptr;
        CHECK(ms2 && ms2->capture() && ms2->windows().size() == 1,
              "with capture on and the window");
        if (ms2) ms2->setCapture(false);
        CHECK(saveTomlText(m2).find("capture") == std::string::npos,
              "CAPTURE OFF: CONFIG SAVE leaves it out");
    }

    SECTION("mouse -- a window's name: a board by its id, a terminal window by its unit");
    {
        Machine     m;
        std::string err;
        CHECK(loadTomlText(R"(
[machine]
name = "mousewin"

[[board]]
type  = "interfacer4"
id    = "if4"
users = "0-3"
)",
                           "mousewin", m, err),
              "a machine with an Interfacer 4 loads");
        Board* b = m.find("if4");
        if (!b) return;
        auto tty = std::make_unique<TerminalStream>("terminal", 24, 80,
                                                    std::make_unique<Vt100Emulator>());
        const void* ttyOwner = tty.get();
        CHECK(b->connectStream("user2", std::move(tty), err), "a terminal window on user2");
        CHECK(windowNameFor(m.boards(), dynamic_cast<const void*>(b)) == "if4",
              "the board's own window is named by the board");
        CHECK(windowNameFor(m.boards(), ttyOwner) == "if4:user2",
              "a terminal window is named by its unit");
        int other = 0;
        CHECK(windowNameFor(m.boards(), &other).empty() && windowNameFor(m.boards(), nullptr).empty(),
              "any other owner has no name");
    }
}
