# my packet tracer setup

Cisco Packet Tracer 9.0.1 on Linux with a black theme, a start about 9.5 times
faster, and no network access.

![A sample network on the black canvas](screenshot.png)

| Seconds from launch | Stock | This setup |
|---|---|---|
| Main window on screen | 4.62 | 0.49 |
| Start finished | 4.93 | 1.08 |

Median of five starts each, on a ThinkPad with Void Linux, files already in the
disk cache. Between the two rows the window is visible, but the extensions are
still loading.

No Cisco file is changed or included here. Everything happens in memory, through
two small libraries that are loaded with the program. You need your own copy of
Packet Tracer from [Cisco Networking Academy](https://www.netacad.com/). The
sign-in and the licence check are not touched.

## Install

You need `g++`, `binutils`, `firejail` and the Qt 6 headers (`qt6-base-devel` on
Void, other names elsewhere).

```sh
git clone https://github.com/bedeaf/my-packet-tracer-setup
cd my-packet-tracer-setup
./install.sh
```

Then start `packettracer`, open Options > Preferences > Color Scheme and pick
Dark Mode once. The black theme builds on it.

The launcher looks for `bin/PacketTracer` in `/opt/pt/appdir/opt/pt` and
`/opt/pt`. If yours is elsewhere, set `PT_ROOT` to the folder that holds `bin`.

Everything goes into `~/.local`. To remove it, delete `~/.local/bin/packettracer`,
`~/.local/lib/ptdark`, `~/.local/lib/ptfast`,
`~/.local/share/applications/packettracer.desktop` and `~/.cache/ptfast.list`.

## Switches

| Variable | Effect |
|---|---|
| `PTDARK=0` | Stock colours |
| `PTFAST=0` | Stock start, without the gateway fix |
| `PTFAST_LOG=1` | Print a timeline of the start |
| `PT_ROOT=dir` | Folder that holds `bin/PacketTracer` |
| `PT_JAIL="..."` | Extra firejail options |

## What is in it

**`ptdark`** draws the canvas black, black lines and labels white, and white notes as
dark boxes with light text. Colours stay as they are. Labels get a black edge, so
they stay readable over cables and coloured areas. It also swaps the greys of the
built-in dark stylesheet and inverts the white device buttons.

**`ptfast`** removes waiting and repeated work from the start:

- about 3 seconds of fixed sleeps, for a progress bar and a splash screen
- extension modules, custom devices and pictures are decoded on other cores
- the window is drawn first, the extensions load right after it
- the web engine starts when something first needs it
- device icons are written to `/tmp` without slow compression

It also fixes a bug of Packet Tracer 9.0.1. A default gateway set on a PC with
`ipconfig IP MASK GATEWAY` was lost as soon as the PC window closed, because the
program wrote the outdated field of the Config tab back. The same happened after
`ipv6config`. Now the field is written back only if you typed in it.

**`packettracer`** starts the program in firejail without network access, and
turns off background services of the built-in browser.

## Limits

- `ptfast` works only with the 9.0.1 build it was made for. It checks the build ID
  and does nothing on any other, so the start is then simply the stock one, and the
  gateway fix is off.
- Without network access, multiuser connections to other computers and online
  sign-in do not work. Remove `--net=none` from the launcher to allow them.
- Tested on one computer, on x86_64.

Not affiliated with Cisco. MIT licence, see [LICENSE](LICENSE).
