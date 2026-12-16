<!-- GENERATED FROM THE PROGRAM ITSELF. Do not edit by hand.
     Every default, range and description below is printed from the same tables the
     monitor resolves against, so it cannot disagree with the program you are running. -->

# Quick reference

## Contents

- Getting out, and back in
- Editing the command line
- Command line
- Monitor commands
- Boards
- Machines
- A machine file, in one look
- Endpoints — `CONNECT <id>:<unit> <endpoint>`

## Getting out, and back in

| Key | Does |
|---|---|
| `^E` | **STOP** — stop the machine and take the keyboard back. Nothing is lost. |
| `RUN` | Resume, at the exact instruction it stopped on. |
| `QUIT` | Leave. (There is no `EXIT`.) |

## Editing the command line

`Tab` completes what you are typing — a command, then a board id, then its property names, then a property's values (`SET mem0 fill=` then `Tab`); a second `Tab` lists the choices. `Up`/`Down` walk the command history, saved per directory in `.pascal100_history`.

| Key | Does |
|---|---|
| `Ctrl-A` / `Ctrl-E` (or `Home` / `End`) | start / end of line |
| `Alt-B` / `Alt-F` (or `Ctrl-Left` / `Ctrl-Right`) | back / forward one word |
| `Ctrl-W` / `Ctrl-K` / `Ctrl-U` | erase word behind / to end of line / whole line |
| `Backspace` / `Delete` | erase before / under the cursor |

## Command line

```
pascal100 [machine] [options]

  machine            a built-in name, or a config file (has a '/' or ends .toml).
                     Omitted: ./pascal100.toml if there is one, else `default`.
  -m, --machine <n>  ALWAYS a built-in name -- never a file.
  -f, --file <path>  ALWAYS a file -- never a built-in name.
  -n, --none         empty backplane: no boards, no memory, nothing.
  -l, --list         list the built-in machines and exit.
  -s, --script <f>   run a command script, then exit with its status. Paths in
                     it are relative to the script's folder.
  -x, --exec <cmd>   run one monitor command (repeatable), then exit.
                     -x and -s stop at the first command that fails.
  -i, --interactive  after --script/--exec, stay in the monitor.
      --set <text>   change a setting for this run, before the machine's startup
                     commands (repeatable). The text is what follows SET at the
                     prompt: --set "cpu0 clock_hz=2000000".
                     -s, -x, -i and --set cannot be used with --mcp.
      --mcp          MCP server on stdio.
      --mirror <sink>  with --mcp: mirror the console so a person can watch and
                     take over. socket:PORT (telnet in), or on macOS and Linux
                     pty or pty:LINK (open the link with a terminal program), or
                     serial:DEVICE[?baud=N] (a terminal on a real port, 9600 baud
                     8N1 by default). Add ?ro for watch-only.
      --log <file>   with --mcp: write what the guest prints to a text file, as
                     it prints it. An ordinary file; starts empty each run.
      --tool-log <sink>  with --mcp: show each tool call and its result, so a
                     person can see what the assistant does. A file (starts
                     empty each run), or pty, pty:LINK, socket:PORT or
                     serial:DEVICE as for --mirror. Watch-only.
  -v, --version      print the version and exit.
  -h, --help         print this help and exit.
```

## Monitor commands

Type the part before the bracket.

| Command | Does | Usage |
|---|---|---|
| `BO[ARDS]` | List, add, or remove boards on the backplane. | `BOARDS [LIST]\|ADD <type> <id> [k=v...]\|REMOVE <id>` |
| `B[REAK]` | Set a breakpoint on an address (on one core, if you name it), or a memory or I/O access. | `BREAK [[<board>:<unit>] <addr> \| MEM R\|W <addr> \| IO R\|W <port>] [IF <expr> \| LOADS <expr>] [TRACE ON\|OFF]` |
| `COM[PARE]` | Compare a range of memory against another address. | `COMPARE <range> <addr>` |
| `C[ONFIG]` | Load or save the whole machine as a TOML file. | `CONFIG LOAD <f.toml> \| CONFIG SAVE <f.toml>` |
| `CONN[ECT]` | Attach a serial unit to an endpoint (console, socket, file, ...). | `CONNECT <id>:<u> <endpoint>` |
| `CONS[OLE]` | Shortcut for SHOW CONSOLE and SET CONSOLE. | `CONSOLE [<k>=<v>...]` |
| `DE[POSIT]` | Write bytes into memory at an address. | `DEPOSIT <byte> \| DEPOSIT NEXT <bytes...> \| DEPOSIT <addr> <bytes...>` |
| `DI[SASM]` | Disassemble memory into instructions. | `DISASM [<board>:<unit>] [<addr>\|<seg:off>\|<range>] [n] [CPU=8080]` |
| `DISC[ONNECT]` | Shortcut for CONNECT <id>:<u> null: unplug the endpoint. | `DISCONNECT <id>:<u>` |
| `DISP[LAY]` | Close every video window until the guest runs again. | `DISPLAY CLOSE` |
| `DO` | Run a file of monitor commands, one per line, as if typed. | `DO <file>` |
| `D[UMP]` | Show memory as hex and ASCII. | `DUMP [<board>:<unit>] [<addr>\|<range>] [WIDTH=16]` |
| `E[DIT]` | Enter bytes into memory interactively from an address. | `EDIT <addr> [ROM]` |
| `EX[AMINE]` | Load an address into the program counter, and show that byte. | `EXAMINE [<addr>]` |
| `FA[ULT]` | Make a sector of a mounted disk bad, to test the retry code of a guest. | `FAULT [<id>:<u> [LIST \| ADD <t>/<h>/<s> <kind> [count=N] \| CLEAR <t>/<h>/<s> [<kind>] \| CLEAR ALL]]` |
| `F[ILL]` | Fill a range of memory with a byte. | `FILL <range> <byte>` |
| `HE[LP]` | Show help for a command. | `HELP [<command>]` |
| `H[ISTORY]` | Replay the recent instruction (or bus-cycle) history. | `HISTORY [BUS\|CPU] [<board>:<unit>] [n]` |
| `I[N]` | Read a byte from an I/O port. | `IN <port>` |
| `L[OAD]` | Load a file into memory (binary, Intel hex or S-record). | `LOAD <file> [AT <addr>] [FORMAT=BIN\|HEX\|SREC] [ROM]` |
| `MA[CHINE]` | Load a built-in machine by name (MACHINE none empties the backplane). | `MACHINE <name> \| MACHINE none` |
| `M[OUNT]` | Put a disk image into a drive, or a ROM image into a socket; a .imd is converted to a raw .dsk beside it. | `MOUNT <id>[:<u>] <file>\|tnfs://<host>[:<port>]/<path> [WP] [CREATE] [k=v...]` |
| `MOUS[E]` | Move a serial mouse, press its buttons, choose the windows that move it, or let them capture the pointer. | `MOUSE <id>:<u> [MOVE dx dy \| PRESS b \| RELEASE b \| CLICK b \| WINDOW w ON\|OFF \| CAPTURE ON\|OFF]` |
| `MOV[E]` | Copy a range of memory to another address. | `MOVE <range> <dest> [ROM]` |
| `N[EXT]` | Step one instruction, running any CALL/RST to completion. | `NEXT` |
| `NO[BREAK]` | Remove a breakpoint, or all of them. | `NOBREAK [id]` |
| `NOP[ASTE]` | Stop a PASTE that is not finished. | `NOPASTE` |
| `O[UT]` | Write a byte to an I/O port. | `OUT <port> <byte>` |
| `PA[STE]` | Send a host file of any size to the guest's keyboard, as if pasted. | `PASTE <file>` |
| `P[OWER]` | Power-cycle the machine -- the only thing that clears RAM. | `POWER` |
| `Q[UIT]` | Leave the simulator. | `QUIT` |
| `REGI[ON]` | Add a RAM or ROM region to a memory board. | `REGION ADD <id> type=ram\|rom at=<addr> [<key>=<value>...]` |
| `RE[GS]` | Show the CPU registers (SET REG changes one). | `REGS [<board>:<unit>] \| SET REG <r>=<v>` |
| `RES[ET]` | Reset the machine, keeping RAM (RESET CPU resets just the processor). | `RESET [CPU]` |
| `REST[ORE]` | Load machine state back from a snapshot. | `RESTORE <file>` |
| `R[UN]` | Start or resume the machine, optionally at an address. | `RUN [addr]` |
| `SA[VE]` | Write a range of memory out to a file. | `SAVE <file> <range> [FORMAT=BIN\|HEX\|OCTAL\|PRN]` |
| `SEA[RCH]` | Find bytes or a string in a range of memory. | `SEARCH <range> <bytes...>\|"str"` |
| `SE[T]` | Change a property of a board, the console, display, a register, the bus, or the machine. | `SET <id>[:<u>]\|CONSOLE\|DISPLAY\|TERMINAL\|MACHINE\|REG\|BUS <k>=<v>` |
| `SH[OW]` | Display the state of a board, the bus, or the machine. | `SHOW <id>[:<unit>]\|BOARDS\|BOARD <type> [UNITS]\|MACHINES\|MACHINE [<name>]\|BUS [MAP\|IO\|IRQ\|DMA\|CONTENTION]\|ROMS\|MOUNTS\|PATHS\|CONSOLE\|DISPLAY\|TERMINAL\|SERIAL\|DEBUG\|SYMBOLS\|CLOCK\|VERSION` |
| `SN[APSHOT]` | Save the whole machine state to a file. | `SNAPSHOT <file>` |
| `STA[RTUP]` | Edit the machine's boot list (the commands CONFIG SAVE saves as startup = [...]). | `STARTUP [ADD <command> \| REMOVE <n> \| CLEAR]` |
| `S[TEP]` | Run one instruction (or n), showing the registers after each. | `STEP [<board>:<unit>] [n]` |
| `SY[MBOLS]` | Load or clear a symbol table for disassembly. | `SYMBOLS LOAD <file> [REPLACE] \| SYMBOLS CLEAR` |
| `T[RACE]` | Log every bus cycle while the machine runs. | `TRACE ON\|OFF [file] [MASK=IN,OUT,IRQ,DMA,CONTENTION]` |
| `TY[PE]` | Feed text to the guest as if typed at its keyboard. | `TYPE "text"` |
| `U[NMOUNT]` | Take a disk or ROM out of its unit. | `UNMOUNT <id>:<u>` |
| `W[HO]` | Say which board answers an address or I/O port. | `WHO <addr> \| WHO IO <port>` |

## Boards

**CPU**

| Type | What it is |
|---|---|
| `8085` | Generic 8085 CPU board |
| `cpu286` | CompuPro CPU 286: an 80286 on a 16-bit bus |
| `cpu8588` | CompuPro CPU 8085/88: 8085 + 8088, one on line |
| `cpu8687` | CompuPro CPU 86/87: an 8086 on a 16-bit bus |
| `pascal100` | Digicomp Pascal-100: Z80 + WD MicroEngine, one active |
| `spuz` | CompuPro SPUZ: slave processor, own Z80H |
| `z80` | Generic Z80 CPU board |

**Memory**

| Type | What it is |
|---|---|
| `memory` | RAM/ROM board: plain, unbanked memory regions |

**Disk**

| Type | What it is |
|---|---|
| `disk1` | CompuPro Disk 1: uPD765A floppy controller with DMA |
| `disk1a` | CompuPro Disk 1A: uPD765A floppy controller with DMA |
| `disk2` | CompuPro Disk 2: hard disk controller (Fujitsu 2300), DMA |
| `disk3` | CompuPro Disk 3: intelligent ST506 hard disk controller, DMA |
| `jadedd` | Jade Double D: double-density controller, own Z80 |
| `mdriveh` | CompuPro M-Drive/H: 512K RAM disk on two I/O ports |
| `selch` | CompuPro Selector Channel: the Disk 2's DMA cycles |
| `tarbell` | Tarbell #1011: single-density floppy controller |
| `tarbelldd` | Tarbell #2022: double-density floppy controller |

**Serial**

| Type | What it is |
|---|---|
| `2sio` | MITS 88-2SIO: two 6850 serial ports |
| `interfacer1` | CompuPro Interfacer 1: two serial channels |
| `interfacer3` | CompuPro Interfacer 3: eight serial channels |
| `interfacer4` | CompuPro Interfacer 4: three serial, Centronics, parallel |
| `io4` | SSM IO-4: two serial + two parallel ports |

**Video**

| Type | What it is |
|---|---|
| `cadzilla` | CADzilla: HD63484 ACRTC graphics board with a Bt453 RAMDAC |
| `pcvideo` | CompuPro PC Video: 6845 color display, PC keyboard |

**Other**

| Type | What it is |
|---|---|
| `hostbridge` | Host Bridge: file transfer to the host (not a period board) |
| `ss1` | CompuPro System Support 1: interrupts, timer, clock, serial |

## Machines

| Machine | What it is |
|---|---|
| `default` | The machine you get when you name none: a CompuPro-style IEEE 696 workbench. |

## A machine file, in one look

```toml
[machine]
name    = "mine"           # then every board, written out (base = "x.toml" starts from a file)
startup = ["RUN 0"]        # the operator's own keystrokes. There is no BOOT verb.

[[board]]                  # type + a NEW id      -> ADD the card
type = "interfacer1"       # type + an id from the base -> REPLACE it outright
id   = "if1"               # NO type + an id      -> MODIFY the one already there
swap_ports = true          # remove = true        -> PULL THE CARD OUT

  [board.unit.a]           # a unit's own settings
  connect = "console"

  [[board.region]]         # a list the card owns (memory)
  type = "ram"
  at   = 0000              # hex: it is an address
  size = "56K"             # decimal: it is a size

  [[board.drive]]          # a list the card owns (disk controllers)
  unit  = 0
  mount = "cpm.dsk"        # relative to THIS FILE

[console]                  # the window you started pascal100 in -- not a board
strip7out = true
base      = octal          # read/print the wire class in split octal
```

**Paths:** a path *inside* a machine file is relative to **that file**. A path you
*type* is relative to **your shell**.

## Endpoints — `CONNECT <id>:<unit> <endpoint>`

| Endpoint | Is |
|---|---|
| `console` | the host terminal. Exactly one unit may hold it. |
| `null` | nowhere. Writes vanish, reads never come. |
| `loopback` | itself — what you write comes back. |
| `scripted` | a caller in place of a human — what MCP and the tests type into. |
| `socket:PORT` | **listens**, as a raw pipe — for a program at the far end. `?banner` greets each caller. |
| `socket:HOST:PORT` | **calls out**, as a raw pipe. |
| `telnet:PORT` | **listens**, speaking Telnet — this is telnet-in for a person. Greets each caller; `?banner=off` stops it. |
| `telnet:HOST:PORT` | **calls out**, taking the telnet client's part. |
| `serial:DEVICE` | a real serial port on this host. |
| `pty` | a pseudo-terminal (macOS and Linux): open `/tmp/pascal1000` with a terminal program. `pty:LINK` selects the name. |
| `in:PATH` | a host file as a reader. `?cps=N` paces it. |
| `out:PATH` | a host file as a punch — 8-bit clean, never truncating. |
| `terminal` | a window the simulator draws itself (SDL builds). `?emulation=vt100\|adm3a\|vt52\|h19`, `?size=COLSxROWS`. |
| `mouse` | a serial mouse the guest reads: `?protocol=microsoft\|logitech\|mousesystems`, `?window=WIN` (a board id or `<id>:<u>`) moves it from that window, `?capture=on` makes a click there grab the pointer (Ctrl+Alt lets go). `MOUSE` moves it from the monitor. |
| `printer:QUEUE` | a real print queue on this host. |
| `<endpoint>\|FILE` | a tap: append `\|FILE` to any endpoint to also log the line. `?fmt=text` = plain text, only what the guest prints. |
| `<endpoint>\|socket:PORT` | a live mirror: `telnet` in to watch and take over. `?ro` = watch-only. |
| `<endpoint>\|pty[:LINK]` | the same mirror on a pseudo-terminal (macOS and Linux): open `/tmp/pascal1000`, or `LINK`, with a terminal program. |
| `<endpoint>\|serial:DEVICE` | the same mirror on a real serial port, 8N1: a hardware terminal watches and types. `?baud=N` (default 9600), `?ro`. |

