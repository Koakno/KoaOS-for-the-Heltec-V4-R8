# KoaOS for Heltec V4

> **Experimental branch (0.17).** Builds on the stable 0.10 release (the code on `main`) and adds VGA and RCA video, a desktop with floating
> windows and a PS/2 mouse, several terminals running at once, windows for installed apps (ABI 4), a Bluetooth keyboard, OLED drawing for
> apps and an `i2c` shell command. 0.15 and later were developed on the **V4-R8**; the build, the desktop and RCA output have also been run on the original
> V4. The 0.17 link has not been tested on hardware yet.

A small Unix-style operating system for the **Heltec WiFi LoRa 32 V4** (ESP32-S3). Flash it once, log in over USB,
and you have a pocket computer with a shell, a text editor, GPS, Wi-Fi, weather and LoRa APRS, plus *experimental* video output (**VGA or RCA composite**) with a **windowed desktop**, and a **Bluetooth keyboard**.
Then **install apps over Wi-Fi without ever reflashing**, or write your own with the included SDK.

*KoaOS is an independent project and is not made or endorsed by Heltec. "Heltec" is used only to say which board it runs on.*

---

## Getting started

You need a Heltec WiFi LoRa 32 **V4** (not V3: KoaOS needs the V4's PSRAM; the V4-R8 has its own build, see [Heltec V4-R8](#heltec-v4-r8-work-in-progress)), a USB cable, and the Arduino IDE
(or ArduinoDroid on Android).

1. **Install libraries** from the Library Manager: `U8g2`, `TinyGPSPlus`, `RadioLib` and `NimBLE-Arduino` (version **2.5.1**, for the
   Bluetooth keyboard; if you do not want Bluetooth, put `#define KOA_NO_BLE` at the top of `KoaOS/koa_ble.h` and skip this library).
2. **Install the patched Wasm3:** copy `lib/Wasm3` into your Arduino `libraries` folder (so you have `libraries/Wasm3`).
   Keep only one Wasm3 folder there.
3. **Open `KoaOS/KoaOS.ino`**, choose the board and settings from [Flash settings](#flash-settings), and upload.
4. **Open a serial terminal** on the board's USB port (Arduino Serial Monitor, PuTTY, or a serial app on your phone).
   Anything you type also shows on the board's OLED.
5. **Log in:** `root` / `1234`, then try:

```
root@koa:~# help
root@koa:~# free              # must show a psram line; 0/0 means PSRAM is off
root@koa:~# wifi scan
root@koa:~# wifi connect <ssid> <password>
root@koa:~# gps
root@koa:~# weather
root@koa:~# gui               # experimental: windowed desktop on VGA, or on RCA if `rca on` is running (see below)
```

That is already a working system: the shell, editor, GPS, weather, APRS tools, Wi-Fi, the experimental desktop and the video and Bluetooth
commands are built into the firmware, so there is something to play with right after flashing. When you want more, see [Installing apps](#installing-apps).

---

## What it is

KoaOS turns the V4 into a small, self-contained device you operate from a terminal: no phone app, no PC needed once it is
flashed. It is **not Linux** and does not try to be. It is a compact embedded OS built around three ideas:

- **A real shell and filesystem.** Login, processes, files, an editor, simple scripts.
- **Apps you can install and remove at runtime.** The firmware stays put; apps are separate packages.
- **The OS owns the hardware.** Apps ask for Wi-Fi, GPS, LoRa, display or pins, and the OS grants, shares or refuses.
  Two apps cannot fight over the radio or the same pin.

## How it works

```
 your computer / phone                         Heltec V4
 ┌────────────────────┐   Wi-Fi (HTTP)   ┌──────────────────────────────┐
 │ repo_server.py     │ ───────────────▶ │ install <app>                │
 │ folder of .esp     │                  │   verify SHA-256, store      │
 └────────────────────┘                  │   in LittleFS                │
        ▲                                │                              │
        │ make (SDK)                     │ KoaOS firmware (Arduino C++) │
   C source ──▶ wasm32 ──▶ .esp          │   shell · processes · files  │
                                         │   resource manager (caps+pins)│
                                         │   wasm3 interpreter ──▶ apps │
                                         └──────────────────────────────┘
```

- **Firmware:** one Arduino sketch (`KoaOS/`). It provides the shell, LittleFS storage, Wi-Fi, GPS, LoRa and the
  built-in tools, plus the **ABI**: the list of functions apps can call.
- **Apps:** C programs compiled to WebAssembly and run by [wasm3](https://github.com/wasm3/wasm3), an interpreter.
  App memory lives in PSRAM, inside a sandbox, so a crashing app does not take the OS down.
- **Packages (`.esp`):** a manifest, the app files and a SHA-256, in one file.
- **Capabilities:** a manifest line such as `requires=wifi,gps` declares what an app may use. The app must also acquire
  each resource at run time. Anything else returns a permission error.
- **Repository:** `install` downloads packages from a small Python server you run on a computer or phone on the same Wi-Fi.

## Built-in commands

```
help clear uname uptime  free df ls cat rm echo   date whoami reboot gps
edit <file> (or nano, vi)   neofetch (or fetch)   ps kill sleep exit (or logout)   pins
i2c scan | get <addr> [reg] [count] | set <addr> <byte>...          (hex; the OLED's I2C bus, GPIO17/18)
wifi   aprs   aprsd   weather       run install uninstall apps
vga on|off|status|boot on|off                                       (VGA output, experimental)
rca on|off|status|boot on|off|test|pos <n>|drive <0-3>|black <2-6>|color on|off|sat <n>   (RCA composite output, experimental)
gui | gui boot on|off | gui fb psram|ram                            (desktop on VGA or RCA, experimental)
ble on|off|scan [all]|pair <n>|status|forget|boot on|off           (Bluetooth keyboard, experimental)
```
The shell supports `>`, `>>` and `&`, and runs simple shell scripts. `edit` is a Nano-style editor. `i2c` is for checking wiring without
writing an app: it talks to whatever you connect to the OLED's SDA/SCL pins (see [The SDK in short](#the-sdk-in-short)).

## VGA output and the desktop (`gui`) - experimental

> **Experimental.** `vga` and `gui` are new, tested by one person on one monitor. They are off until you type the command, and
> nothing else in the system depends on them. Expect rough edges, and please report what you find.

**VGA text (optional).** Type `vga on` and the console is mirrored to a VGA monitor (640x480, 80x30 text); `vga off` stops it and
gives the pins back. `vga boot on` starts it at every boot. Each scanline is generated on the fly from the text buffer in internal
RAM, so no PSRAM is used (PSRAM is too slow for video). Wiring: GPIO4 R, GPIO5 G (GPIO15 on the V4-R8), GPIO6 B, GPIO47 HSYNC, GPIO48 VSYNC (through
about 220-330 ohm), GND to the VGA ground pins. VGA uses no pixel clock pin, so GPIO3 is free for the mouse. While VGA is on, those
pins belong to the OS (`pins` shows `vga`), so apps get a "busy" error for them. Needs arduino-esp32 3.x; add `#define KOA_NO_VGA`
at the top of `koa_vga.h` to compile it (and the desktop) out on older cores.

**The desktop.** `gui` opens a desktop with icons, a Start menu, a taskbar with clock and Wi-Fi bars, and floating windows. It draws
320x240 by default; **Settings > Display** switches to **640x480** (VGA only). The picture is 4 bits per pixel: a 38 KB framebuffer at
320x240, 150 KB in PSRAM at 640x480. If `rca on` is running it draws on the composite output instead.

**Mouse (PS/2).** Clock on **GPIO3**, data on **GPIO16**. Click icons and buttons, drag title bars, `_` minimizes, `x` closes. PS/2 is a
5 V bus and the ESP32-S3 is **not** 5 V tolerant: power the mouse from 3.3 V (tested with one mouse) or use a level shifter. On the
V4-R8, GPIO16 is also the RCA pin, so there is no mouse while RCA runs.

**Keyboard** (USB serial or a paired [Bluetooth keyboard](#bluetooth-keyboard-ble---experimental)): **Alt-Tab** next window, **Alt-D**
show desktop, **Esc** close window (on the empty desktop: Start menu), **Ctrl-C** leave the desktop. While a terminal window has focus,
all other keys go to it, including Esc and Ctrl-C; **Alt-D** then **Esc** reaches the Start menu. **PgUp/PgDn** scroll back.

| Icon | What it does |
|---|---|
| Files | browse LittleFS, open files in the editor, create and delete |
| Editor | small text editor (up to 3000 bytes per file), Ctrl-S saves |
| Settings | tabs for Wi-Fi, Bluetooth, Display and System |
| GPS | speed, satellites, position, altitude, time |
| Apps | installed apps; each opens in its own window |
| Terminal | a shell in a window; `exit` closes it |
| Turn Off | reboot, or exit to the console |

**Several things at once.** Up to **4 terminal windows**, each with its own shell, input, scrollback and Ctrl-C, and whatever runs in them
keeps running while you use another window. Closing a window ends the programs in it. Apps built for [ABI 4](#the-sdk-in-short) can open
real windows (up to 2 at once); `meshcore` does.

`gui boot on` starts the desktop at every boot, **before the login prompt**, so anyone with the board can open a terminal without the
password. It is off by default.

## RCA composite video (`rca`) - experimental

`rca on` sends the console to a composite (RCA) display on **GPIO6** (**GPIO16** on the V4-R8); `rca off` releases the pins, `rca boot on|off` starts it at boot.
Type `gui` while it is on and the desktop is drawn on the composite output instead of VGA. It uses the same trick as VGA: no
framebuffer for the output, every scanline is built on the fly, and one pin sends a pulse-density bit stream that an RC filter at the
jack turns into sync, black and white. Text is 40x24 and the desktop is drawn at 320x240.

| Mode | Bit clock | Lines | What you get |
|---|---|---|---|
| Monochrome (default) | 25 MHz | 15.625 kHz, 60.3 Hz, 259 lines per frame | NTSC-style black and white; the desktop's 8 colors become three gray levels. Gives a usable picture on real hardware, but it looks "off"; color mode looks better |
| Color (`rca color on`, **experimental**) | 28.636 MHz (8x the NTSC color subcarrier) | 15.734 kHz, about 60.75 Hz | NTSC color: the 8 desktop colors come out as colors |

```
GPIO6 --[ 180 ohm ]--+-- RCA center pin        (or: GPIO6 -[100 ohm]- pot end 1, wiper -> center pin, end 2 -> GND)
                     |
              470 pF .. 1 nF  (add it if black looks hatched; monochrome only, see below)
                     |
GND -----------------+-- RCA shield            (GPIO3 is a dummy clock pin: leave it unconnected)
```

On the V4, GPIO6 is also VGA's blue pin, so use one output at a time (the second one says "pins busy"), and unplug the VGA cable while using RCA:
a monitor's 75 ohm load would halve the signal. On the V4-R8 the composite output is on **GPIO16** (use it in place of GPIO6 in the
diagram above), so the VGA cable can stay plugged in. VGA and RCA still run one at a time: they share the same video engine and the GPIO3 clock pin.

| Command | What it does |
|---|---|
| `rca on` / `rca off` | start or stop the output (`rca` alone means `rca on`); `rca off` refuses while the desktop is running |
| `rca status` | on/off, start at boot, picture position, drive, black level, color mode, saturation |
| `rca boot on\|off` | start RCA at every boot (saved) |
| `rca test` | toggle a test picture: gray bars, one-pixel columns and a white frame |
| `rca pos <n>` | picture position, 3..16, smaller = higher (default 8, saved). Use it if the picture sits too high or low or the bottom is cut off |
| `rca drive <0-3>` | output strength of the composite pin, 3 = strongest (default, not saved) |
| `rca black <2-6>` | monochrome black level, 5 = 50% (default), 4 = darker, more contrast (not saved) |
| `rca dither on\|off` | checkerboard dither for the desktop's in-between grays (monochrome only, saved, applies live) |
| `rca color on\|off` | experimental NTSC color (saved). If RCA is running outside the desktop it restarts by itself; with the desktop open, leave it, then `rca off`, `rca on` |
| `rca sat <0-150>` | color saturation in percent, default 60 (not saved) |

**Color mode needs a much lighter filter.** The color signal has ripple at 3.58 MHz and 7.16 MHz, so the RC filter at the jack must pass
at least about 6 MHz: try 100-220 pF or no capacitor at all. The 470 pF to 1 nF capacitor above is for monochrome.

**Palette (16 entries).** A desktop pixel is a 4 bit palette index, not a color. Entries 0-7 are the eight pure colors; entries 8-15 are UI roles
(`C_NAVY` desktop, `C_STEEL` taskbar, `C_LIME`, `C_ORNG`, `C_SKY`, `C_GOLD`, `C_GRAY`, `C_CHAR`; see `koa_gfx.h`). Each output has its own table:
VGA and RCA color use the nearest pure color (`gfxPalRgb`), monochrome RCA turns each role into a gray (`gfxPalGray`). A gray is how many of a pixel's
4 pulse bits are on, so black at 2 bits (default) leaves only 3 whole levels, and `rca black 4` (1 bit) leaves 4. `rca dither on` alternates two
patterns in a checkerboard for half steps: about 5 levels with the default black, 7 with `rca black 4`. Roles that land on the same level are
unavoidable (8 roles, 5-7 levels); experimental, tune on your own display.

Status: `rca` is experimental. On a real V4 the monochrome mode gives a functional picture that looks wrong, so **we recommend `rca color on`** (with the lighter filter above). The first test on a real V4 found that the pin
delivered too little amplitude at the monitor, which is why `rca drive` defaults to the strongest setting. The scanline generators are also checked on a PC with `make rcatest`.

## Bluetooth keyboard (`ble`) - experimental

> **Experimental.** Tested on one keyboard. Off until you type `ble on`.

Type on the OLED, a VGA monitor or an RCA display without a computer or phone: the V4 acts as a Bluetooth LE host for a **BLE HID keyboard** and feeds
its keys into the console exactly like the USB serial terminal, so the shell, `edit`, `gui` and apps need no changes.

```
ble on                  start the Bluetooth stack
ble off                 stop it
ble scan                scan for 6 seconds and list keyboards in range, up to 8 (put the keyboard in pairing mode first; "ble scan all" lists everything)
ble pair 0              pair with entry 0; if the keyboard asks for a passkey it is shown on screen: type it on the keyboard, Enter
ble status              connected?, keyboard battery, start at boot?
ble forget              drop the bond and the remembered keyboard
ble boot on|off         start BLE at every boot (the paired keyboard then reconnects by itself)
```

How to tell if a keyboard will work: it must be BLE (not classic Bluetooth) and expose the HID service (UUID 0x1812), which the free
nRF Connect phone app shows. Dongle (2.4 GHz) keyboards are not Bluetooth and do not work. A BLE keyboard talks to one device per
pairing slot, so disconnect it from your phone or use another slot. A sleeping keyboard does not advertise: press a key and it
reconnects within a few seconds. Layout is US. Needs the **NimBLE-Arduino 2.5.1** library; `#define KOA_NO_BLE` at the top of
`koa_ble.h` leaves it all out. While BLE is on it uses roughly 40-60 KB of internal RAM, and BLE and Wi-Fi share one radio: while Wi-Fi is actively
being used (a large download, or the moment `weather` runs) the keyboard drops out, and it reconnects shortly after Wi-Fi goes quiet.

## Capabilities

- Login, multitasking processes (`ps`, `kill`), background jobs, LittleFS files that survive reboots and reflashes (same partition scheme)
- GPS with a shared on/off manager: several programs can use it, and it powers down when nobody needs it
- Wi-Fi client, HTTP/HTTPS (TLS is in the firmware, so apps do not need their own)
- Weather from Open-Meteo, LoRa APRS (`aprs`, `aprsd` daemon)
- Experimental: video output on VGA or RCA composite (`vga`, `rca`), with a windowed desktop (`gui`), PS/2 mouse, multiple terminals and app windows
- Experimental: a Bluetooth LE keyboard for the console (`ble`), working alongside USB serial
- `i2c scan|get|set` from the shell, on the OLED's own I2C bus
- Installable apps: `install`, `uninstall`, `apps`, with a private `/data/<app>/` folder for each
- App access to: Wi-Fi, GPS, LoRa, GPIO, UART (2 ports), I2C (also on the OLED's own bus), SPI, drawing on the OLED, files, a hardware RNG,
  SHA-256, HMAC-SHA256, AES-128, and IPC so a command like `app start` can talk to a running `app` daemon
- OS-enforced pin allow-list. GPS, radio, OLED, USB and power-switch pins can never be handed to an app, and `pins` shows
  who owns what. Everything an app holds is released when it exits or is killed.

## Limitations (please read)

- **V4 and V4-R8 only.** Other boards (including the V3) have no PSRAM and are not supported. See [Heltec V4-R8](#heltec-v4-r8-work-in-progress) for what has been tested there.
- **Input.** You type over the USB serial terminal or on a paired BLE keyboard (`ble`); the desktop also takes a PS/2 mouse. There is no
  on-board keyboard yet (I2C keyboard support is planned).
- **GPIO is an app API, not a driver.** Apps can drive pins, UARTs, I2C and SPI today, but there are no OS-level drivers
  built on top of it yet (for example, no I2C keyboard driver).
- **Not available to apps yet:** GPIO interrupts, PWM, ADC, command-line arguments, free-form drawing on the VGA/RCA
  desktop (ABI 4 apps get widgets; `koa_oled_*` draws on the OLED).
- **Video and Bluetooth are experimental.** VGA and the desktop were tested on one monitor and BLE on one keyboard; RCA, and RCA color most
  of all, are the newest. VGA and RCA share the video engine (and GPIO6 on the V4), so only one runs at a time. BLE and Wi-Fi share one radio, so the keyboard drops out while Wi-Fi is actively in use and comes back shortly afterwards.
- **Apps are interpreted:** heavy maths is slow. Limits: `.wasm` up to 256 KB, about 1 MB of PSRAM per app (1.5 MB on the V4-R8).
- **Security is basic.** The default login is a convenience, not protection: anyone holding the board can reflash it.
  `install` uses plain HTTP, and the SHA-256 in a package catches corruption but does not prove who made it.
  Only install from servers you control. The firmware runs no network server, so nothing listens on Wi-Fi.
- **No SSH client, public app repository, or USB file transfer yet.** See [ROADMAP.md](ROADMAP.md).
- **MeshCore is a client only.** It does not repeat other nodes' traffic. The first direct message with a contact takes a while to set up, because the crypto runs in the interpreter.

## Flash settings

Use the Arduino IDE board **Heltec WiFi LoRa 32 (V4)**, or **ESP32S3 Dev Module** (ArduinoDroid has no V4 entry) with:

| Setting | Value |
|---|---|
| JTAG Adapter | Integrated USB JTAG |
| PSRAM | **QSPI PSRAM** (required) |
| Flash Mode / Size | QIO 80MHz / 16MB (128Mb) |
| Arduino Runs On / Events Run On | Core 1 / Core 1 |
| USB Mode | Hardware CDC and JTAG |
| USB CDC On Boot | Enabled |
| USB Firmware MSC / DFU On Boot | Disabled / Disabled |
| Upload Mode | UART0 / Hardware CDC |
| Partition Scheme | **No OTA (2MB APP/2MB SPIFFS)** |
| CPU Frequency | 240MHz (WiFi) |
| Upload Speed | 512000 |
| Core Debug Level | None |
| Erase All Flash Before Sketch Upload | Disabled |
| Zigbee Mode | Disabled |

ESP32 Arduino core **3.x** (tested with 3.3.2). Core 4.0.0 does not build (`mbedtls/aes.h` not found).

**From the command line** (Linux, V4-R8), from the repository root:
```
U=https://espressif.github.io/arduino-esp32/package_esp32_index.json
arduino-cli core update-index --additional-urls $U
arduino-cli core install esp32:esp32@3.3.2 --additional-urls $U
arduino-cli lib install U8g2 TinyGPSPlus RadioLib NimBLE-Arduino@2.5.1
FQBN=esp32:esp32:esp32s3:PSRAM=opi,FlashSize=16M,FlashMode=qio,PartitionScheme=no_ota,USBMode=hwcdc,CDCOnBoot=cdc
arduino-cli compile -b $FQBN --libraries lib --build-path /tmp/koa KoaOS
arduino-cli upload -b $FQBN -p /dev/ttyACM0 --input-dir /tmp/koa KoaOS
```
For the V4 use `PSRAM=enabled` and comment out `KOA_BOARD_V4R8` (see below). `arduino-cli` uses `KoaOS/partitions.csv`, whose first
partitions match the No OTA scheme.

Changing the partition scheme erases the filesystem on the next flash; reflashing with the same
scheme keeps your files and apps, including when you switch between the stable and experimental builds. If you would rather patch the stock Wasm3 library yourself, run
`python3 tools/patch_wasm3.py` (see `lib/Wasm3/KOAOS-PATCH.md`). Without the patch, apps refuse to start.

## Heltec V4-R8 (work in progress)

The V4-R8 (ESP32-S3R8, 8 MB **octal** PSRAM) has a different pinout from the V4 and needs its own build. Flashing the V4 build onto it
boots, but PSRAM, radio and GPS do not work.

1. Arduino IDE board **WiFi LoRa 32 (V4 R8)** (or ESP32S3 Dev Module) with **PSRAM = OPI PSRAM**. Everything else as in the table above.
2. In `KoaOS/koa_board.h`, `#define KOA_BOARD_V4R8` must be active. It is **on** in this branch: put `//` in front of it to build for the V4.
3. After flashing, `free` should print `board: Heltec V4-R8`, a psram line of about 8 MB and a `pools:` line. If the boot screen says
   `NO PSRAM (set OPI)`, the PSRAM setting is wrong.

What changes from the V4 (pin changes are from Heltec's wiki page "WiFi LoRa 32 V4 R8"):

| | V4 | V4-R8 |
|---|---|---|
| Vext control | GPIO36 | GPIO40 |
| GNSS power | GPIO34 | GPIO42 |
| LoRa PA control (`LR_FEM_PA`) | GPIO46 | GPIO5 (46 is now the LED) |
| VGA green wire | GPIO5 | GPIO15 (5 is the PA control) |
| RCA composite video | GPIO6 | GPIO16 |
| GPIO33-37, 26-32 | usable on some V4s | octal PSRAM and flash: always locked |

Apps can no longer ask for GPIO5, 40 or 42 on the R8. `make boardtest` in `koaos-sdk` checks the pin policy for both boards.

**PSRAM split on the R8 (8 MB):** about 6 MB for apps (up to 1.5 MB each), 1 MB for the system, 1 MB for graphics. Apps cannot touch the
system and graphics pools. Terminal window text and scrollback (about 47 KB each) and app window lists come from the system pool; GUI
buffers from the graphics pool; `free` shows how full each pool is. `gui fb psram|ram` chooses where the 320x240 framebuffer lives
(640x480 is always PSRAM).

**Status:** VGA, the PS/2 mouse, the desktop, terminal windows, Wi-Fi and the windowed MeshCore app have been run on a real V4-R8.
The other R8 pin changes come from Heltec's documentation and have not all been checked. Before relying on the radio, check the PA control
pin (GPIO5) and the Vext and GNSS switch polarity (`KOA_VEXT_ON_LEVEL`, `KOA_GNSS_ON_LEVEL`) against the schematic, and keep an antenna
connected.

## Link: messages and files between boards (0.17, new)
Boards find each other directly over **ESP-NOW**, no router needed. With ESP-NOW turned off they use UDP broadcast on the Wi-Fi network
they share. It is **off** until you turn it on.

```
link on                        # beacon; others appear in `link devices`
link channel 6                 # 1 to 10; while on an access point its channel is used instead
link msg all hello
link send koa-1a2b /home/notes.txt
link ls koa-1a2b               # files in its /share
link get koa-1a2b notes.txt
link accept | reject | cancel
link name base | espnow on|off | autoaccept on|off | boot on|off | status
```
On the desktop: **Start > Pager** (messages, file offers, `/ls`, `/get name`, `/send /path`), **Settings > Connections > ESP-NOW**, and
**Start > Tasks**, a task manager.

**Files.** Received files go to `/inbox` and are never run. Other devices can only fetch what you put in `/share`. The board asks before
taking a file unless `link autoaccept on`. Every file is checked with SHA-256. One send and one receive at a time. The filesystem is about
1.9 MB.

**Not secure.** Nothing is encrypted or authenticated: anyone nearby with this code can read traffic, send messages, offer files and fetch
`/share`, and device names can be copied. Do not put secrets there.

**From a computer**, with an ESP8266 (NodeMCU) as the radio: flash `tools/koalink/koalink_bridge`, then
```
sudo apt install python3-serial
cd tools/koalink
python3 koalink.py -c 1 list
python3 koalink.py send koa-1a2b notes.txt
python3 koalink.py get koa-1a2b notes.txt
```
Use the same channel as the board (`-c`). `python3 tools/koalink/test_link.py` tests the protocol on a PC with packets being lost.

## Installing apps

Put `.esp` files (for example the ones in `apps/prebuilt/`) in a folder on a computer or phone and serve it:
```
python3 koaos-sdk/tools/repo_server.py apps/prebuilt 8000
```
Then on the board (same Wi-Fi):
```
install -s <host-ip>:8000     # set the repository once
install -l                    # list what is available
install meshcore
meshcore                      # type /quit to leave
```
`repo/` has MeshCore 0.2, which opens a window on the desktop and **needs firmware 0.16** (ABI 4). `apps/prebuilt/` keeps the older
console-only build for older firmware.

Remove an app with `uninstall <app>`; `apps` lists what is installed.

## Apps included

| App | Needs | What it does |
|---|---|---|
| built in: `gps`, `wifi`, `weather`, `aprs`, `aprsd`, `edit`, `gui` (experimental) | n/a | Part of the firmware, ready right after flashing |
| `hellowasm` | nothing | Smallest example app |
| `gpswatch` | gps | Shows GPS fix information |
| `webget` | wifi | Fetches a URL over HTTP/HTTPS |
| `meshcore` | lora | MeshCore chat/companion client; 0.2 has a window on the desktop |
| `iodemo` | gpio, i2c | Blinks one pin and scans an I2C bus (pins chosen in the source) |
| `i2cscan` | i2c, display | Lists every device on the OLED's I2C bus (GPIO17/18) and shows the list on the OLED |
| `oleddemo` | display | Tries every `koa_oled_*` call: three font sizes, a frame, a line, a bitmap and a bouncing ball |
| `pca9555` | i2c, display | Reads and drives a PCA9555 16-bit I2C GPIO expander on the OLED's bus, and shows both ports on the OLED. Finds the chip by itself at 0x20..0x27; tested on hardware with the chip at 0x20 |

`hellowasm`, `gpswatch`, `webget` and `meshcore` are in `apps/prebuilt/`. `iodemo`, `i2cscan`, `oleddemo` and `pca9555` are SDK example apps that need ABI 2 or 3:
build them with `make <name>` in `koaos-sdk/` (`make iodemo`, ...). `repo/` holds built copies of some `.esp` files.

**MeshCore status:** adverts, channel messages and direct messages work over the air. The first direct message with a contact takes a while to set up, because the crypto runs in the interpreter.
It also passes the native tests in `koaos-sdk/tests` against scripted traffic. It is a client only and does not repeat other nodes' traffic.
Feedback is welcome.

## The SDK in short

`koaos-sdk/` lets you write apps in C and build them into `.esp` packages. You need `clang` with `wasm-ld`, `python3` and
`make` on a PC, or use GitHub Actions or Termux if you only have a phone (`koaos-sdk/BUILD-ON-PHONE.md`).

```c
#include "koaos.h"
int koa_main(void) {
  koa_puts("hi");
  return 0;
}
```
```
cd koaos-sdk
make myapp            # -> dist/myapp.esp
make serve            # serve it to the board
```

What the SDK gives an app (ABI v4, 66 functions): console I/O, files in a private folder, time and RNG, IPC, Wi-Fi and HTTP(S),
GPS, LoRa (config, CAD, TX, RX), crypto helpers, GPIO, UART, I2C and SPI on OS-approved pins, I2C on the OLED's own bus
(GPIO17/18, shared with the display), drawing on the OLED and windows on the desktop (labels, buttons, lists, a text log and a text input). Apps declare what they
need in `manifest` and pick pins at run time, so changing a wire never needs a rebuild. There is no libc; the SDK provides
`koa_printf` and a few string functions. Full details: `koaos-sdk/README.md`.

## What is in this repository

```
KoaOS/            firmware sketch: KoaOS.ino, esp_pkg.h (.esp parser), koaos_abi.h (the ABI), koa_io.h (pin policy),
                  koa_vga.h (VGA text + graphics driver), koa_rca.h (RCA driver), koa_rcagen.h (RCA scanline generator),
                  koa_gfx.h (drawing), koa_gui.h (the desktop), koa_term.h (terminal windows), koa_appwin.h (app windows),
                  koa_ps2mouse.h, koa_board.h (V4 / V4-R8), partitions.csv, koa_font.h, koa_ble.h (Bluetooth LE glue), koa_hid.h (keyboard reports)
lib/Wasm3/        patched wasm3 Arduino library (MIT, see lib/Wasm3/LICENSE)
koaos-sdk/        app SDK: headers, mini libc, Makefile, esppack and repo_server tools, native tests, and example apps
                  (hellowasm, gpswatch, webget, meshcore, iodemo, i2cscan, oleddemo, pca9555)
apps/prebuilt/    ready-to-install .esp apps (hellowasm, gpswatch, webget, meshcore)
repo/             built .esp files (current compiler flags, includes iodemo); same format as apps/prebuilt/
repo_server.py    copy of koaos-sdk/tools/repo_server.py
examples/         tiny shell-script examples and a script package
tools/            patch_wasm3.py
.github/          workflow that builds every app to .esp on GitHub
ROADMAP.md        what is done and what is planned
CHANGELOG.md
```

## Tests

These run on a normal computer, from `koaos-sdk/`:

| Command | What it checks |
|---|---|
| `make selftest` | the SDK's printf against the system libc |
| `make iotest` | the pin policy and the manifest parser (also with every pin allowed, to prove the OS pins stay refused) |
| `make apptest` | the `i2cscan`, `oleddemo` and `pca9555` apps against a fake OS, a fake PCA9555 and a fake screen |
| `make hidtest` | the keyboard report translator used by the Bluetooth keyboard |
| `make rcatest` | the RCA composite scanline generator |
| `make mctest` | the MeshCore crypto and app logic against scripted radio traffic |
| `make guitest` | compiles the desktop on a PC, drives it with scripted keys and writes screenshots (PPM) to `koaos-sdk/gui_shots/`, so you can see layout changes without flashing |

Apps are built to WebAssembly with clang and run on a real V4.

## Memory and stack notes

App memory lives in PSRAM. Where the Arduino core allows PSRAM task stacks, so does each app's interpreter stack, and a small internal-RAM
task makes the OS calls for it (PSRAM stacks must never touch flash). `#define KOA_WASM_PSRAM_STACK 0` turns this off. wasm3 has no tail
calls on this chip, so stack use grows with the longest straight-line run of code. The interpreter task gets 72 KB
(`WASM_TASK_STACK`), and the SDK builds apps with `-Os -fno-unroll-loops` to keep those runs short.

## Credits

- [wasm3](https://github.com/wasm3/wasm3) by Volodymyr Shymanskyy and Steven Massey (MIT)
- [MeshCore](https://github.com/meshcore-dev/MeshCore), whose protocol the `meshcore` app speaks
- U8g2, TinyGPSPlus, RadioLib, NimBLE-Arduino, arduino-esp32

## License

MIT, see `LICENSE`. The bundled wasm3 library keeps its own MIT license in `lib/Wasm3/LICENSE`.
