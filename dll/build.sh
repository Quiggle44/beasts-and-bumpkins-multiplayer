#!/bin/sh
# Builds dsound.dll (bbnet) with clang + lld-link, without the Windows SDK.
set -e
CF="--target=i686-pc-windows-msvc -O2 -ffreestanding -fno-builtin -nostdlib -fno-stack-protector -fno-exceptions -fno-asynchronous-unwind-tables -mno-sse -Wall -Wno-unused-parameter"
mkdir -p build
for l in kernel32 user32 ws2_32; do llvm-dlltool -m i386 -k -d lib/$l.def -l lib/$l.lib; done
for f in core plat_win game_win; do clang $CF -c $f.c -o build/$f.obj; done
lld-link /dll /out:build/dsound.dll /def:dsound.def /entry:DllMain /nodefaultlib /machine:x86 /subsystem:windows /safeseh:no /opt:ref \
  build/core.obj build/plat_win.obj build/game_win.obj lib/kernel32.lib lib/user32.lib lib/ws2_32.lib
# network core tests on Linux: gcc -O2 -o test_game core.c plat_posix.c test_game.c -lpthread
