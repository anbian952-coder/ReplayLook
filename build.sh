#!/bin/sh
# Build ReplayLook.asi with mingw-w64 g++
set -e
g++ -O2 -Wall -Wextra -Wno-cast-function-type -shared -static -o ReplayLook.asi ReplayLook.cpp
echo "[ok] ReplayLook.asi built"