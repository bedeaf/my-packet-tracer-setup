#!/bin/sh
# Rebuild ptdark.so (needs qt6-base-devel). Qt is not linked: Packet Tracer brings its own.
cd "$(dirname "$0")" && exec g++ -std=c++17 -O2 -fPIC -shared -Wl,-z,lazy \
    -DQT_NO_VERSION_TAGGING -DQT_NO_DEBUG -I/usr/include/qt6 ptdark.cpp -o ptdark.so -ldl
