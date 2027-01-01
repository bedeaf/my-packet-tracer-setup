#!/bin/sh
# Build both libraries and install them with the launcher into ~/.local.
set -e
cd "$(dirname "$0")"
for c in g++ firejail nm objcopy; do command -v $c >/dev/null || { echo "missing: $c" >&2; exit 1; }; done
bin=$HOME/.local/bin lib=$HOME/.local/lib apps=$HOME/.local/share/applications
mkdir -p "$bin" "$apps"
for l in ptdark ptfast; do
    mkdir -p "$lib/$l"
    cp $l/$l.cpp $l/build.sh "$lib/$l/"
    sh "$lib/$l/build.sh"
done
install -m 755 packettracer "$bin/packettracer"
icon=packettracer
for i in /opt/pt/appdir/app.png /opt/pt/art/app.png; do [ -r $i ] && { icon=$i; break; }; done
sed "s#@BIN@#$bin/packettracer#; s#@ICON@#$icon#" packettracer.desktop > "$apps/packettracer.desktop"
echo "Installed. In Packet Tracer pick Options > Preferences > Color Scheme > Dark Mode once."
case ":$PATH:" in *":$bin:"*) ;; *) echo "Put $bin in front of your PATH." ;; esac
