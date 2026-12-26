# Roadmap

Where KoaOS is and where it is going. This is a plan, not a promise: priorities change as people use it.
Status as of release **0.16** (experimental branch; the stable release is 0.10 on `main`).

**Legend:** ✅ done · 🟡 partly done · ⬜ planned

## Done

| | Feature | Notes |
|---|---|---|
| ✅ | Installable apps | `install`, `uninstall`, `apps`; private `/data/<app>/` per app; wasm and script packages |
| ✅ | Local Wi-Fi repository | `koaos-sdk/tools/repo_server.py` serves a folder; the board uses `install -s`, `-l`, `<app>` |
| ✅ | `.esp` package format | magic + manifest + file table + payload + SHA-256 (`esp_pkg.h`, `esppack.py`) |
| ✅ | SDK | C to wasm32 with clang and wasm-ld, mini libc, Makefile, example apps, native tests, Termux and GitHub Actions paths |
| ✅ | OS-managed hardware | `koa_acquire` / `koa_release` for Wi-Fi, GPS, LoRa, display, GPIO, UART, I2C, SPI (ABI 2) |
| ✅ | Pin policy | firmware allow-list in `koa_io.h`; GPS, radio, OLED, USB and power pins are permanently reserved; one owner per pin; everything released on exit or kill; `pins` shows ownership |
| ✅ | Capability checks | manifest `requires=` is enforced (`wifi`, `gps`, `lora`, `display`, `gpio`, `uart`, `i2c`, `spi`) |
| ✅ | VGA text output | `vga on|off`, 640x480, no framebuffer, pins claimed in the pin table and released on `vga off` |
| ✅ | RCA composite output | `rca on|off`, GPIO6 (GPIO16 on the V4-R8), 40x24 text, `gui` uses it when it is on; first tried on a V4 |
| ✅ | Bluetooth keyboard | `ble`: pairs with a BLE HID keyboard and types into the console, so the shell, editor and desktop work without a PC |
| ✅ | Graphical desktop | `gui`: floating windows on VGA (320x240 or 640x480) or RCA; files, editor, settings, GPS, app launcher; PS/2 mouse, USB serial or Bluetooth keyboard |
| ✅ | Multitasking terminals | up to 4 terminal windows with separate shells running side by side |
| ✅ | Windows for installed apps | ABI 4 widgets; MeshCore uses them |
| ✅ | MeshCore client | adverts, channels and direct messages work over the air; windowed on the desktop |
| ✅ | Display API for apps | `requires=display`: `koa_oled_*` draws on the OLED; the console steps aside while an app holds it (ABI 3) |
| ✅ | I2C on the OLED bus | `koa_i2c_open(17, 18, hz)` shares the display's bus (locked, 400 kHz max, display chip protected); `i2c` shell command |

## In progress / partly done

| | Feature | What exists | What is missing |
|---|---|---|---|
| 🟡 | Package security | SHA-256 integrity check on every `.esp`; capability enforcement | signatures, and "verified / unknown / corrupt" trust levels |
| 🟡 | USB and Wi-Fi together | Wi-Fi install works; USB is a serial terminal | installing packages and moving files over USB |
| 🟡 | RCA color | `rca color on`: NTSC color on the same pin as monochrome, saturation with `rca sat` | marked experimental: needs more testing on real displays |
| 🟡 | Persistence and recovery | firmware and apps are separate; `uninstall` removes a broken app without reflashing | a dedicated recovery mode beyond reset + shell |

## Next: 0.17, networking (planned)

- ⬜ **ESP-NOW** with selectable channel (fixed to the access point's channel while Wi-Fi is connected).
- ⬜ **File transfer** between boards, with the receiver asked first.
- ⬜ **ESP8266 bridge** so a computer can send files to and from the board.
- ⬜ **Pager-style messaging** over LoRa, else ESP-NOW or Wi-Fi.
- ⬜ **LoRa link** with host and join modes, one device transmitting at a time under host control.
- ⬜ **Connections** settings tab (Wi-Fi, Bluetooth, LoRa), more settings, and a task manager.

## Hardware and input

- ⬜ **GPIO-based drivers.** Apps can already drive pins, UART, I2C and SPI. What is missing is OS-level drivers built on top.
- ⬜ **I2C keyboard support**, so the board can be used without a USB terminal or Bluetooth.
- ⬜ **GPIO interrupts / edge waits**, **PWM** and **ADC** for apps.
- ⬜ **Canvas widget**, so ABI 4 apps can do free-form drawing in their windows.
- ⬜ Command-line arguments for apps (the ABI has no call for them yet).
- ⬜ Optional per-app pin lists in the manifest as an extra lock, SPI with several chip-selects.

## Later

- ⬜ **SSH client**, so the V4 can log in to PCs and servers over Wi-Fi and act as a tiny portable terminal.
  Example: `ssh user@192.168.1.50`.
- ⬜ **Public / community app repository.** `install <name>` would search a configured online repository, download the
  package, verify it and install it. This depends on package signatures above.
- ⬜ **USB storage / file transfer** (serial, storage or MTP modes). The OS and the host computer must never write the same
  filesystem at once, so KoaOS would suspend its own access while a computer has it.
- ⬜ **MeshCore:** consider repeating, learned direct routes and retries.
- ⬜ **Other boards** with PSRAM, if there is demand.

## Direction

KoaOS is meant to stay a small embedded OS designed for the ESP32-S3, not a port of Linux. The milestone that makes it a
platform is already met: flash the OS once, install apps separately, let anyone build apps with the SDK, and let other V4
users install them over Wi-Fi from a repository they control. What remains is deepening it: stronger trust in packages,
public distribution, richer hardware support and network tools.
