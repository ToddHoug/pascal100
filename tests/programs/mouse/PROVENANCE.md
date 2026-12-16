# MOUSEHEX: a serial mouse test program

`MOUSEHEX` is a small 8080 program written for pascal100's `mouse` endpoint. It is used by
`tests/acceptance/mouse.cmake` with the machine file `mouse.toml`.

| File | What it is |
|---|---|
| `MOUSEHEX.ASM` | The source. CR/LF line ends and a Ctrl-Z at the end, as CP/M needs. |
| `MOUSEHEX.PRN` | The listing from the CP/M assembler. |
| `MOUSEHEX.HEX` | The Intel HEX file that the test loads. |
| `mouse.toml` | A Z80, 64K of RAM, and an Interfacer 4 at 10h. User 1 is the mouse. |
| `mouse-window.toml` | The same, with a PC Video window that moves the mouse and a terminal window for the output. For a check by hand. |

## What the program does

1. It sets up Interfacer 4 user 2 at 9600 baud, 8N1, for its output.
2. It sets up user 1 at 1200 baud, 7N1, and turns on RTS and DTR. The mouse gets power and
   sends its ident `M`. The label `READY` (0127h) is after this step.
3. It reads ten bytes from the mouse: the ident and three packets. It prints each byte in hex
   on user 2. A new line starts before each byte that has bit 6 set (the first byte of a
   Microsoft packet).
4. It stops with `DI` and `HLT`.

Started at `ENDLES` (0155h) instead of 0100h, it does steps 1 to 3 and then reads ten bytes
more, for ever. `mouse-window.toml` uses this for the check by hand.

The program uses no operating system. It starts at 0100h.

## How it was built

Built on 2026-12-15 in the `examples/cpm22` machine, with the Digital Research assembler `ASM`
on that disk. `R` copied the source in, and `W` copied the `.HEX` and `.PRN` out. The assembly
printed no error letters.
