#!/bin/sh
# Rebuild ptfast.so (needs qt6-base-devel). Qt is not linked: Packet Tracer brings its own.
# Qt data symbols are made weak, so a shell that inherits LD_PRELOAD still starts.
cd "$(dirname "$0")" && g++ -std=c++17 -O2 -fPIC -Wall -DQT_NO_VERSION_TAGGING -DQT_NO_DEBUG \
    -I/usr/include/qt6 -c ptfast.cpp -o ptfast.o &&
nm ptfast.o | awk '$1 == "U" && /QByteArray6_emptyE|QCoreApplication4selfE|staticMetaObjectE$|_ZT[IV].*Q/ {print $2}' > weak.txt &&
objcopy --weaken-symbols=weak.txt ptfast.o &&
g++ -shared -Wl,-z,lazy ptfast.o -o ptfast.so -ldl && rm -f ptfast.o weak.txt
