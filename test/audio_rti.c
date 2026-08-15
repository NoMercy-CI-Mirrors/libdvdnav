/*
 * Copyright (C) 2026 Saifelden Mohamed Ismail, VideoLAN
 *
 * Authors: Saifelden Mohamed Ismail <saifeldenmi@gmail.com>
 *
 * This file is part of libdvdnav, a DVD navigation library.
 *
 * libdvdnav is free software; you can redistribute it and/or
 * modify it under the terms of the GNU Lesser General Public License
 * as published by the Free Software Foundation; either version 2.1 of
 * the License, or (at your option) any later version.
 *
 * libdvdnav is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the GNU
 * Lesser General Public License for more details.
 *
 * You should have received a copy of the GNU Lesser General Public
 * License along with libdvdnav; if not, write to the Free Software
 * Foundation, Inc., 51 Franklin Street, Fifth Floor, Boston, MA 02110-1301 USA.
 */

/* this test covers the real-time text pages carried in the audio stream */
/* it builds its own disc tables and needs no disc */

#include <stdio.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

#include "dvdnav/dvdnav.h"

static int fails;

static void check(int ok, const char *what) {
  if(!ok) {
    printf("FAIL %s\n", what);
    fails++;
  }
}

static uint8_t block[2048];

static void put16(int at, unsigned v) {
  block[at] = v >> 8;
  block[at + 1] = v;
}

/* a pack with one real-time text packet holding an English and a German unit */
static void build(unsigned flags, uint32_t pts, uint8_t sub_stream) {
  const char *en = "Hello\rWorld\r";
  const char *de = "Hallo\rW\xe9lt\r";
  int packet = 14, header = 9 + 5, data;
  int srps = 8 * 8, en_at = srps, de_at = srps + 8 + (int)strlen(en);
  int end;

  memset(block, 0, sizeof(block));
  block[2] = 0x01;
  block[3] = 0xba;
  block[13] = 0xf8;
  block[packet + 2] = 0x01;
  block[packet + 3] = 0xbd;
  block[packet + 6] = 0x81;
  block[packet + 7] = 0x80;
  block[packet + 8] = 5;
  block[packet + 9] = 0x21 | ((pts >> 29) & 0x0e);
  block[packet + 10] = pts >> 22;
  block[packet + 11] = ((pts >> 14) & 0xfe) | 1;
  block[packet + 12] = pts >> 7;
  block[packet + 13] = ((pts << 1) & 0xfe) | 1;
  data = packet + header;
  block[data] = sub_stream;
  block[data + 3] = 2;
  block[data + 4] = 0x00;
  data += 6;

  put16(data, 1);
  block[data + 2] = 'e';
  block[data + 3] = 'n';
  block[data + 5] = 0x11;
  put16(data + 6, en_at);
  put16(data + 8, 2);
  block[data + 10] = 'd';
  block[data + 11] = 'e';
  block[data + 13] = 0x11;
  put16(data + 14, de_at);

  put16(data + en_at, (int)strlen(en));
  block[data + en_at + 3] = flags;
  block[data + en_at + 6] = 0x04;
  block[data + en_at + 7] = 0x1a;
  memcpy(block + data + en_at + 8, en, strlen(en));
  put16(data + de_at, (int)strlen(de));
  block[data + de_at + 3] = flags;
  block[data + de_at + 6] = 0x04;
  block[data + de_at + 7] = 0x1a;
  memcpy(block + data + de_at + 8, de, strlen(de));

  end = data + de_at + 8 + (int)strlen(de);
  put16(packet + 4, end - (packet + 6));
}

int main(void) {
  dvdnav_dvda_text_page_t page;

  build(0x00, 90000, 0x48);
  check(dvdnav_dvda_parse_realtime_text(block, "en", &page) == DVDNAV_STATUS_OK
        && !strcmp(page.text, "Hello\nWorld"), "the English page is read and the carriage returns become line feeds");
  check(page.pts == 90000, "the page time is the packet timestamp");
  check(page.display_ticks == 0x041a, "the maximum display time is read");
  check(!page.repeat, "a fresh page is not a repeat");
  free(page.text);

  check(dvdnav_dvda_parse_realtime_text(block, "de", &page) == DVDNAV_STATUS_OK
        && !strcmp(page.text, "Hallo\nW\xe9lt") && !strcmp(page.charset, "ISO-8859-1"),
        "the German page is chosen by language and keeps its charset");
  free(page.text);

  check(dvdnav_dvda_parse_realtime_text(block, "xx", &page) == DVDNAV_STATUS_OK
        && !strcmp(page.text, "Hello\nWorld"), "an unknown language falls back to the first one");
  free(page.text);

  build(0x80, 270000, 0x48);
  check(dvdnav_dvda_parse_realtime_text(block, "en", &page) == DVDNAV_STATUS_OK
        && page.repeat && page.pts == 270000, "the repeat flag is read");
  free(page.text);

  build(0x00, 90000, 0xa0);
  check(dvdnav_dvda_parse_realtime_text(block, "en", &page) != DVDNAV_STATUS_OK,
        "an audio packet is not real-time text");

  memset(block, 0, sizeof(block));
  check(dvdnav_dvda_parse_realtime_text(block, "en", &page) != DVDNAV_STATUS_OK,
        "a block with no packet is refused");

  build(0x00, 90000, 0x48);
  put16(14 + 4, 20);
  check(dvdnav_dvda_parse_realtime_text(block, "en", &page) != DVDNAV_STATUS_OK,
        "a packet cut short is refused");

  build(0x00, 90000, 0x48);
  block[14 + 14 + 3] = 8;
  put16(14 + 4, 14);
  check(dvdnav_dvda_parse_realtime_text(block, "en", &page) != DVDNAV_STATUS_OK,
        "a private header longer than the packet is refused");

  check(dvdnav_dvda_parse_realtime_text(NULL, "en", &page) != DVDNAV_STATUS_OK,
        "no block is refused");

  printf(fails ? "%d failure(s)\n" : "ok\n", fails);
  return fails != 0;
}
