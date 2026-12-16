# THE SERIAL MOUSE ACCEPTANCE TEST: a guest reads a `mouse` endpoint through a real Interfacer 4
# user, and prints what it reads.
#
# The machine (tests/programs/mouse/mouse.toml) has a Z80, RAM and an Interfacer 4. User 1 is a
# `mouse`; user 2 writes to the file mouse.out. MOUSEHEX (see PROVENANCE.md there) sets up both
# users, turns on RTS and DTR, then reads ten bytes from the mouse and prints them in hex.
#
# The monitor commands do what an operator or an agent does: stop at READY (0127h), where the
# mouse has power and its ident is on the line; MOVE and CLICK it; run to the program's HLT.
# The guest must read: the ident M (4D); the motion, right 10 and up 3 (4C 0A 3D); the left
# button down (60 00 00); and up (40 00 00).
#
# IF THIS FAILS: tests/test_mouse.cpp proves the packets, and test_interfacer4.cpp proves them
# through the board's ports. A failure only here is in the MOUSE command, the machine file, or
# the endpoint's wiring through the loader.
#
# Expects: -DSIM=<pascal100> -DSRC=<source dir> -DBIN=<binary dir>

set(work "${BIN}/mouse-work")
file(REMOVE_RECURSE "${work}")
file(COPY "${SRC}/tests/programs/mouse" DESTINATION "${work}")
set(dir "${work}/mouse")

execute_process(
  COMMAND           "${SIM}" mouse.toml
                    -x "LOAD MOUSEHEX.HEX"
                    -x "BREAK 127"
                    -x "RUN 100"
                    -x "MOUSE if4:user1 MOVE 10 -3"
                    -x "MOUSE if4:user1 CLICK L"
                    -x "NOBREAK"
                    -x "RUN"
  WORKING_DIRECTORY "${dir}"
  OUTPUT_VARIABLE   out
  ERROR_VARIABLE    out
  TIMEOUT           60
)

if(NOT EXISTS "${dir}/mouse.out")
  message(FATAL_ERROR "mouse: the guest wrote no mouse.out.\n--- transcript ---\n${out}")
endif()
# Compared in hex: the lines end in CR LF, and a CMake string compare of those is not reliable.
file(READ "${dir}/mouse.out" got HEX)
string(HEX "\r\n4D \r\n4C 0A 3D \r\n60 00 00 \r\n40 00 00 \r\n" want)
if(NOT got STREQUAL want)
  message(FATAL_ERROR "mouse: the guest did not read the expected bytes.\n"
                      "--- want ---\n${want}\n--- got ---\n${got}\n--- transcript ---\n${out}")
endif()
string(FIND "${out}" "console on mouse" wrong)
if(NOT wrong LESS 0)
  message(FATAL_ERROR "mouse: RUN called the mouse line the console.\n--- transcript ---\n${out}")
endif()

file(REMOVE_RECURSE "${work}")
message(STATUS "mouse: the guest read the ident, a move and a click from the serial mouse.")
