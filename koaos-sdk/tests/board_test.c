/* board_test.c -- checks the per-board pin policy in KoaOS/koa_board.h + koa_io.h on a PC.
 *   make boardtest      (builds once for the V4 and once with -DKOA_BOARD_V4R8) */
#include <stdio.h>
#include <string.h>
#include "../../KoaOS/koa_io.h"

static int fails = 0;
#define CHECK(c) do { if (!(c)) { printf("FAIL line %d: %s\n", __LINE__, #c); fails++; } } while (0)

int main(void) {
#ifdef KOA_BOARD_V4R8
  /* free for apps on the R8 */
  const int ok[] = { 3, 4, 6, 15, 16, 41, 47, 48 };
  for (unsigned i = 0; i < sizeof(ok) / sizeof(ok[0]); i++) CHECK(kio_pin_allowed(ok[i]));
  /* OS pins that moved or are new on the R8: PA_CTX 5, Vext 40, VGNSS 42, LED 46 */
  CHECK(!kio_pin_allowed(5));  CHECK(!kio_pin_allowed(40)); CHECK(!kio_pin_allowed(42)); CHECK(!kio_pin_allowed(46));
  /* octal PSRAM lines, and the flash/PSRAM block */
  for (int p = 26; p <= 37; p++) CHECK(!kio_pin_allowed(p));
  /* still locked: radio, OLED, GNSS UART, USB, UART0 */
  for (int p = 7; p <= 14; p++) CHECK(!kio_pin_allowed(p));
  CHECK(!kio_pin_allowed(2)); CHECK(!kio_pin_allowed(17)); CHECK(!kio_pin_allowed(18)); CHECK(!kio_pin_allowed(21));
  CHECK(!kio_pin_allowed(19)); CHECK(!kio_pin_allowed(20)); CHECK(!kio_pin_allowed(38)); CHECK(!kio_pin_allowed(39));
  CHECK(!kio_pin_allowed(43)); CHECK(!kio_pin_allowed(44));
  /* even with a wide-open allow list the reserved mask must hold */
  for (int p = 0; p < KIO_NPINS; p++) if ((KOA_IO_RESERVED_MASK >> p) & 1ULL) CHECK(!kio_pin_allowed(p));
  /* the VGA green wire must not sit on a pin the OS owns */
  CHECK(KOA_VGA_PIN_G == 15 && ((KOA_IO_RESERVED_MASK >> KOA_VGA_PIN_G) & 1ULL) == 0);
  /* composite video on GPIO16: a free pin, and not one of the VGA pins (R4 G15 B6 HS47 VS48) */
  CHECK(KOA_RCA_PIN_VIDEO == 16 && ((KOA_IO_RESERVED_MASK >> KOA_RCA_PIN_VIDEO) & 1ULL) == 0);
  CHECK(KOA_RCA_PIN_VIDEO != 4 && KOA_RCA_PIN_VIDEO != KOA_VGA_PIN_G && KOA_RCA_PIN_VIDEO != 6 && KOA_RCA_PIN_VIDEO != 47 && KOA_RCA_PIN_VIDEO != 48);
  CHECK(KOA_PSRAM_SYS_BUDGET + KOA_PSRAM_GFX_BUDGET + 6u * 1024u * 1024u == 8u * 1024u * 1024u);
  CHECK(KOA_WASM_PSRAM_RESERVE == 2u * 1024u * 1024u);
#else
  /* V4 stays exactly as before */
  const int ok[] = { 3, 4, 5, 6, 15, 16, 40, 41, 42, 47, 48 };
  for (unsigned i = 0; i < sizeof(ok) / sizeof(ok[0]); i++) CHECK(kio_pin_allowed(ok[i]));
  CHECK(!kio_pin_allowed(34)); CHECK(!kio_pin_allowed(36)); CHECK(!kio_pin_allowed(46)); CHECK(!kio_pin_allowed(38)); CHECK(!kio_pin_allowed(39));
  CHECK(KOA_VGA_PIN_G == 5);
  CHECK(KOA_RCA_PIN_VIDEO == 6);   /* V4 composite stays on GPIO6 */
  CHECK(KOA_WASM_APP_MEM == 1024u * 1024u);
  CHECK(KOA_WASM_PSRAM_RESERVE == 128u * 1024u);
#endif
  if (fails) printf("board_test (%s): %d FAILED\n", KOA_BOARD_NAME, fails);
  else printf("board_test (%s): all ok\n", KOA_BOARD_NAME);
  return fails != 0;
}
