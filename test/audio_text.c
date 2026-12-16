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

/* this test covers the album and group and track names of the text data manager */
/* it builds its own disc tables and needs no disc */

#include <stdio.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

#include <dvdread/dvd_reader.h>
#include <dvdread/ifo_types.h>

#include "audio/audio_nav.h"

static int fails;

static void check(int ok, const char *what) {
  if(!ok) {
    printf("FAIL %s\n", what);
    fails++;
  }
}

static uint8_t buf[512];
static audio_nav_t audio;

static void put16(int at, unsigned v) {
  buf[at] = v >> 8;
  buf[at + 1] = v;
}

static int text(int at, const char *s) {
  int n = strlen(s);

  memcpy(buf + at, s, n);
  buf[at + n] = 0x09;
  return at + n + 1;
}

static void srp(int index, int code, int start) {
  int at = 28 + 42 + 4 + index * 4;

  buf[at] = code;
  put16(at + 2, start);
}

static void setup(void) {
  int dt = 28 + 42;
  int at = dt + 4 + 12 * 4;
  int album, group, song1, song2, idx, spot, end;

  memset(buf, 0, sizeof(buf));
  memset(&audio, 0, sizeof(audio));

  album = at - dt;
  at = text(at, "Album");
  group = at - dt;
  at = text(at, "Group");
  song1 = at - dt;
  at = text(at, "One");
  song2 = at - dt;
  at = text(at, "Sol\xe9");
  idx = at - dt;
  at = text(at, "Idx");
  spot = at - dt;
  at = text(at, "Spot");
  end = at;

  memcpy(buf, "DVDATXTDT-MG", 12);
  put16(14, 1);
  buf[16] = 0;
  buf[17] = 0;
  put16(18, end - 1);
  buf[20] = 'e';
  buf[21] = 'n';
  buf[23] = 0x11;
  put16(26, 28);
  put16(28 + 2, end - 28 - 1);
  put16(28 + 4, 42);
  put16(28 + 6, 54);
  put16(dt, 12);

  srp(0, 0x01, 0);
  srp(1, 0x30, album);
  srp(2, 0x02, 0);
  srp(3, 0x38, group);
  srp(4, 0x03, 0);
  srp(5, 0x40, song1);
  srp(6, 0x03, 0);
  srp(7, 0x40, song2);
  srp(8, 0x04, 0);
  srp(9, 0x48, idx);
  srp(10, 0x05, 0);
  srp(11, 0x48, spot);

  audio.text = buf;
  audio.text_size = end;
  audio.text_tried = 1;
}

/* the manager file is one sector of padding and then the table above */
/* copies is a bit mask of which of the IFO and the BUP can be opened */
static int copies;
static int32_t at;

dvd_file_t *DVDOpenFile(dvd_reader_t *dvd, int title, dvd_read_domain_t domain) {
  int bit = domain == DVD_READ_INFO_FILE ? 1 : 2;

  (void)dvd;
  (void)title;
  return copies & bit ? (dvd_file_t *)1 : NULL;
}

int32_t DVDFileSeek(dvd_file_t *file, int32_t offset) {
  (void)file;
  return at = offset;
}

ssize_t DVDReadBytes(dvd_file_t *file, void *data, size_t size) {
  (void)file;
  if(at != DVD_VIDEO_LB_LEN || size > sizeof(buf))
    return -1;
  memcpy(data, buf, size);
  return size;
}

void DVDCloseFile(dvd_file_t *file) {
  (void)file;
}

static int load(int which) {
  static amgi_mat_t mat;
  static ifo_handle_t amgi;
  char *t = NULL;
  const char *cs = NULL;
  int found;

  setup();
  mat.txtdt_mgi_sa = 1;
  amgi.amgi_mat = &mat;
  audio.amgi = &amgi;
  audio.dvd = (dvd_reader_t *)1;
  audio.text = NULL;
  audio.text_tried = 0;
  copies = which;
  found = (t = audio_text_get(&audio, "en", 1, 0, 0, 0, 0, 0x30, &cs)) && !strcmp(t, "Album");
  free(t);
  audio_text_free(&audio);
  return found;
}

int main(void) {
  char *t = NULL;
  const char *cs = NULL;

  setup();
  check((t = audio_text_get(&audio, "en", 1, 0, 0, 0, 0, 0x30, &cs)) && !strcmp(t, "Album"),
        "the album title is found");
  free(t);
  check((t = audio_text_get(&audio, "xx", 2, 0, 1, 0, 0, 0x38, &cs)) && !strcmp(t, "Group"),
        "an unknown language falls back to the first one");
  free(t);
  check((t = audio_text_get(&audio, "en", 3, 0, 1, 1, 0, 0x40, &cs)) && !strcmp(t, "One"),
        "the first track name is found");
  free(t);
  check((t = audio_text_get(&audio, "en", 3, 0, 1, 2, 0, 0x40, &cs))
        && !strcmp(t, "Sol\xe9") && !strcmp(cs, "ISO-8859-1"),
        "latin 1 comes back as it is with its charset");
  free(t);
  check((t = audio_text_get(&audio, "en", 2, 0, 1, 0, 0, 0, &cs)) && !strcmp(t, "Group"),
        "item 0 gives the first text of the group");
  free(t);
  check((t = audio_text_get(&audio, "en", 4, 0, 1, 2, 1, 0x48, &cs)) && !strcmp(t, "Idx"),
        "index text");
  free(t);
  check((t = audio_text_get(&audio, "en", 5, 0, 1, 2, 1, 0x48, &cs)) && !strcmp(t, "Spot"),
        "spotlight text");
  free(t);
  check(!(t = audio_text_get(&audio, "en", 4, 0, 1, 1, 1, 0x48, &cs)),
        "no index under the first track");
  check(!(t = audio_text_get(&audio, "en", 4, 0, 1, 2, 2, 0x48, &cs)),
        "no second index");
  check(!(t = audio_text_get(&audio, "en", 3, 0, 1, 3, 0, 0x40, &cs)) && !t,
        "a track past the last one has no text");
  check(!(t = audio_text_get(&audio, "en", 1, 0, 0, 0, 0, 0x31, &cs)),
        "an item the album does not carry has no text");
  check(!(t = audio_text_get(&audio, "en", 2, 0, 2, 0, 0, 0x38, &cs)),
        "a group the disc does not have has no text");
  check(!(t = audio_text_get(&audio, "en", 2, 1, 1, 0, 0, 0x38, &cs)),
        "an audio only group the disc does not have has no text");

  audio.text_size = 40;
  check(!(t = audio_text_get(&audio, "en", 1, 0, 0, 0, 0, 0x30, &cs)),
        "a truncated table is refused");

  setup();
  memcpy(buf + 24, "\xff\xff\xff\xf0", 4);
  check(!(t = audio_text_get(&audio, "en", 1, 0, 0, 0, 0, 0x30, &cs)),
        "a language unit that starts past the table is refused");

  audio.text = NULL;
  check(!(t = audio_text_get(&audio, "en", 1, 0, 0, 0, 0, 0x30, &cs)),
        "a disc with no text data has no text");

  check(load(1), "the text is read from the manager file");
  check(load(2), "the backup is read when the manager file is missing");
  check(!load(0), "a disc with neither copy has no text");

  printf(fails ? "%d failure(s)\n" : "ok\n", fails);
  return fails != 0;
}
