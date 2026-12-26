/*
 * koa_board.h -- everything that differs between the Heltec WiFi LoRa 32 V4 and the V4-R8.
 *
 * Plain preprocessor C (no Arduino calls), so koa_io.h can include it and the PC tests still build.
 *
 * Default board: V4 (ESP32-S3R2, 2 MB quad PSRAM).  Nothing changes for V4 builds.
 * V4-R8 build:   uncomment the next line, or pass -DKOA_BOARD_V4R8, AND set PSRAM to "OPI PSRAM" in the Arduino IDE
 *                (the R8 has 8 MB octal PSRAM; a QSPI build boots but sees no PSRAM and the radio/GPS pins are wrong).
 *
 * R8 pin changes are from Heltec's wiki page "WiFi LoRa 32 V4 R8" (Main Pin Changes table):
 *     Vext_Ctrl 36 -> 40     VGNSS_Ctrl 34 -> 42     LED 35 -> 46     PA_CTX (not broken out on V4) -> 5     GNSS_RST removed
 * GPIO33-37 are used by the octal PSRAM on the S3R8 and must never be driven.
 */
#ifndef KOA_BOARD_H
#define KOA_BOARD_H

#define KOA_BOARD_V4R8

#ifdef KOA_BOARD_V4R8
/* ======================================= Heltec WiFi LoRa 32 V4-R8 ======================================= */
#define KOA_BOARD_NAME       "Heltec V4-R8"

#define KOA_PIN_VEXT         40      /* was 36 */
#define KOA_PIN_GNSS_PWR     42      /* was 34 */
#define KOA_PIN_FEM_PA       5       /* PA_CTX; was 46 (46 is the LED on the R8) */
#define KOA_PIN_LED          46

/* Polarity of the two power switches. V4 values kept. NOT yet checked on a real R8: measure before trusting. */
#define KOA_VEXT_ON_LEVEL    LOW
#define KOA_GNSS_ON_LEVEL    LOW

/* VGA: GPIO5 is PA_CTX on the R8, so the green wire moves to GPIO15 (the 2x2 "additional pins" header). R/B/HS/VS unchanged. */
#define KOA_VGA_PIN_G        15

/* Composite (RCA) video: GPIO16 on the R8 (the 2x2 "additional pins" header), so it no longer shares a pin with VGA blue (GPIO6). */
#define KOA_RCA_PIN_VIDEO    16

/* PSRAM budget (8 MB octal). Apps get everything that is left after the system and graphics pools. */
#define KOA_PSRAM_SYS_BUDGET (1024u * 1024u)    /* 1 MB: kernel big buffers, never given to apps          */
#define KOA_PSRAM_GFX_BUDGET (1024u * 1024u)    /* 1 MB: GUI / video buffers                              */
#define KOA_WASM_APP_MEM     (1536u * 1024u)    /* 1.5 MB per app                                         */
#define KOA_OCTAL_PSRAM      1
/* Where the 320x240 GUI framebuffer lives: 1 = PSRAM (frees 38 KB of internal RAM for Wi-Fi/BLE/apps), 0 = internal RAM.
   The video callback reads it every scanline. Switchable at run time: `gui fb psram|ram` (takes effect at the next gui start). */
#define KOA_GFX_FB_PSRAM     1

/* Pins an app may ask for. Removed vs V4: 5 (PA_CTX), 40 (Vext), 42 (VGNSS). */
#define KOA_IO_ALLOW_MASK ((1ULL << 3)  | (1ULL << 4)  | (1ULL << 6)  | \
                           (1ULL << 15) | (1ULL << 16) | (1ULL << 41) | \
                           (1ULL << 47) | (1ULL << 48))

/* Pins that belong to the OS (or the chip) on the R8, always. */
#define KOA_IO_RESERVED_MASK ((1ULL << 2)  | (1ULL << 5)  | (1ULL << 7)  | \
                              (1ULL << 8)  | (1ULL << 9)  | (1ULL << 10) | (1ULL << 11) | (1ULL << 12) | (1ULL << 13) | (1ULL << 14) | \
                              (1ULL << 17) | (1ULL << 18) | (1ULL << 19) | (1ULL << 20) | (1ULL << 21) | \
                              (1ULL << 26) | (1ULL << 27) | (1ULL << 28) | (1ULL << 29) | (1ULL << 30) | (1ULL << 31) | (1ULL << 32) | \
                              (1ULL << 33) | (1ULL << 34) | (1ULL << 35) | (1ULL << 36) | (1ULL << 37) | \
                              (1ULL << 38) | (1ULL << 39) | (1ULL << 40) | (1ULL << 42) | (1ULL << 43) | (1ULL << 44) | (1ULL << 46))

#else
/* =========================================== Heltec WiFi LoRa 32 V4 ======================================= */
#define KOA_BOARD_NAME       "Heltec V4"

#define KOA_PIN_VEXT         36
#define KOA_PIN_GNSS_PWR     34
#define KOA_PIN_FEM_PA       46
#define KOA_PIN_LED          35

#define KOA_VEXT_ON_LEVEL    LOW
#define KOA_GNSS_ON_LEVEL    LOW

#define KOA_VGA_PIN_G        5
#define KOA_RCA_PIN_VIDEO    6       /* shared with VGA blue on the V4 */

/* V4 (2 MB PSRAM): unchanged from before. No separate system/graphics pools. */
#define KOA_PSRAM_SYS_BUDGET 0u
#define KOA_PSRAM_GFX_BUDGET 0u
#define KOA_WASM_APP_MEM     (1024u * 1024u)
#define KOA_OCTAL_PSRAM      0
#define KOA_GFX_FB_PSRAM     0       /* V4: framebuffer stays in internal RAM (PSRAM video gave stray lines on the quad-PSRAM V4) */
/* KOA_IO_ALLOW_MASK / KOA_IO_RESERVED_MASK: the V4 defaults live in koa_io.h */
#endif

/* PSRAM that is never handed to apps (the system + graphics pools; 128 KB on the V4) */
#ifndef KOA_WASM_PSRAM_RESERVE
#define KOA_WASM_PSRAM_RESERVE ((KOA_PSRAM_SYS_BUDGET + KOA_PSRAM_GFX_BUDGET) > 0 ? (KOA_PSRAM_SYS_BUDGET + KOA_PSRAM_GFX_BUDGET) : (128u * 1024u))
#endif

#endif /* KOA_BOARD_H */
