#include "../TamaTime/src/c/dial_prefs.h"

#include <assert.h>
#include <string.h>

static void check_layout(void) {
  // An absent preference word must preserve the previous watchface defaults.
  DialPrefs d = dial_unpack(0);
  assert(!d.battery && !d.date && !d.format && !d.accent && !d.info && !d.disconnect);
  assert(d.leading_zero && d.pet_vibe && !d.english && !d.disconnect_vibe);
  assert(!d.hourly && !d.quiet_icon && !d.low_power);

  // Exercise all 21 packed bits together, including reserved selector values.
  const uint8_t format[] = {0, 1, 2, 0};
  const uint8_t accent[] = {0, 1, 2, 3, 4, 5, 0, 0};
  const uint8_t disconnect[] = {0, 1, 2, 0};
  for (uint32_t word = 0; word < 0x200000u; ++word) {
    d = dial_unpack(word);
    assert(d.battery == (word & 0x03));
    assert(d.date == ((word & 0x1c) >> 2));
    assert(d.format == format[(word & 0x60) >> 5]);
    assert(d.leading_zero == !(word & 0x80));
    assert(d.accent == accent[(word & 0x700) >> 8]);
    assert(d.info == ((word & 0x1800) >> 11));
    assert(d.pet_vibe == !(word & 0x2000));
    assert(d.english == !!(word & 0x4000));
    assert(d.disconnect == disconnect[(word & 0x18000) >> 15]);
    assert(d.disconnect_vibe == !!(word & 0x20000));
    assert(d.hourly == !!(word & 0x40000));
    assert(d.quiet_icon == !!(word & 0x80000));
    assert(d.low_power == !!(word & 0x100000));
  }
}

static void check_clock(void) {
  for (int system24 = 0; system24 <= 1; ++system24) {
    assert(dial_24h(dial_unpack(0), system24) == system24);
    assert(dial_24h(dial_unpack(0x20), system24));
    assert(!dial_24h(dial_unpack(0x40), system24));
    assert(dial_24h(dial_unpack(0x60), system24) == system24);
  }
  for (int charge = 0; charge <= 100; ++charge) {
    for (int external = 0; external <= 1; ++external) {
      DialPrefs normal = dial_unpack(0), saver = dial_unpack(0x100000);
      assert(dial_seconds(normal, true, charge, external));
      assert(!dial_seconds(normal, false, charge, external));
      assert(dial_seconds(saver, true, charge, external) == (external || charge >= 21));
      assert(!dial_seconds(saver, false, charge, external));
    }
  }
  // No signal on startup, duplicate ticks, missed minutes or quiet/unfocused watches.
  for (int prior = -1; prior <= 60; ++prior) {
    for (int minute = -1; minute <= 60; ++minute) {
      for (unsigned flags = 0; flags < 8; ++flags) {
        DialPrefs d = dial_unpack((flags & 1) ? 0x40000 : 0);
        bool signal = dial_hour_signal(d, prior, minute, flags & 2, flags & 4);
        assert(signal == (flags == 3 && prior == 59 && minute == 0));
      }
    }
  }
}

static void check_dates(void) {
  const char *const formats[2][8] = {
    {"LUN 2 MAR", "2 MAR", "LUN 2", "02/03", "03/02", "", "LUN 02/03", "02.03.26"},
    {"MON 2 MAR", "2 MAR", "MON 2", "02/03", "03/02", "", "MON 02/03", "02.03.26"}
  };
  const char *const days[] = {"DOM LUN MAR MER GIO VEN SAB", "SUN MON TUE WED THU FRI SAT"};
  const char *const months[] = {"GEN FEB MAR APR MAG GIU LUG AGO SET OTT NOV DIC",
                                "JAN FEB MAR APR MAY JUN JUL AUG SEP OCT NOV DEC"};
  char text[24];
  for (unsigned lang = 0; lang < 2; ++lang) {
    struct tm date = {.tm_year = 126, .tm_mon = 2, .tm_mday = 2, .tm_wday = 1};
    for (unsigned i = 0; i < 8; ++i) {
      dial_date(text, sizeof(text), dial_unpack(lang << 14 | i << 2), &date);
      assert(strcmp(text, formats[lang][i]) == 0);
    }
    DialPrefs d = dial_unpack(lang << 14);
    date.tm_mday = 12;
    for (int day = 0; day < 7; ++day) {
      date.tm_wday = day;
      for (int month = 0; month < 12; ++month) {
        date.tm_mon = month;
        char expected[16];
        snprintf(expected, sizeof(expected), "%.3s 12 %.3s", days[lang]+4*day, months[lang]+4*month);
        dial_date(text, sizeof(text), d, &date);
        assert(strcmp(text, expected) == 0);
      }
    }
  }
  struct tm date = {.tm_year = 100, .tm_mon = 1, .tm_mday = 29, .tm_wday = 2};
  dial_date(text, sizeof(text), dial_unpack(7u << 2), &date);
  assert(strcmp(text, "29.02.00") == 0);
  DialPrefs d = dial_unpack(0);
  memset(text, 'x', sizeof(text));
  dial_date(text, 0, d, &date);
  assert(text[0] == 'x');
  dial_date(text, 1, d, &date);
  assert(text[0] == 0 && text[1] == 'x');
  dial_date(text, 4, d, &date);
  assert(strcmp(text, "MAR") == 0 && text[4] == 'x');
  const struct tm invalid[] = {{.tm_wday = -1}, {.tm_wday = 7}, {.tm_mon = -1}, {.tm_mon = 12}};
  for (size_t i = 0; i < sizeof(invalid)/sizeof(invalid[0]); ++i) {
    text[0] = 'x';
    dial_date(text, sizeof(text), d, &invalid[i]);
    assert(text[0] == 0);
  }
}

int main(void) {
  check_layout();
  check_clock();
  check_dates();
  puts("Dial preferences OK");
  return 0;
}
