#include "test.h"

#include "core/machine.h"
#include "config/toml.h"
#include "host/display.h"
#include "host/endpoint.h"
#include "host/terminal/vt100.h"
#include "host/terminal/stream.h"
#include "host/mouse_stream.h"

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
