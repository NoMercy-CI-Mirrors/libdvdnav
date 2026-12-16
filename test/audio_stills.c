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

/* this test covers the still pictures of a track and when each one is due */
/* it builds its own disc tables and needs no disc */

#include <stdio.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

#include <dvdread/ifo_types.h>
#include <dvdread/nav_types.h>

#include "audio/audio_nav.h"

#include "check.h"

static atsi_track_timestamp_t ts[2];
static atsi_track_pointer_t ptr[2];
static ats_pg_asv_pbi_srp_t ranges[2];
static asv_dlist_t dlist[6];
static asv_srpt_t srpt[6];
static asvs_mat_t mat;
static atsi_title_index_t index_row;
static atsi_title_record_t rec;
static atsi_title_table_t table;
static ifo_handle_t atsi;
static ifo_handle_t amgi;
static audio_nav_t audio;

static void setup(void) {
  memset(&audio, 0, sizeof(audio));
  memset(&atsi, 0, sizeof(atsi));
  memset(&amgi, 0, sizeof(amgi));
  memset(&table, 0, sizeof(table));
  memset(&rec, 0, sizeof(rec));
  memset(&index_row, 0, sizeof(index_row));
  memset(ts, 0, sizeof(ts));
  memset(ptr, 0, sizeof(ptr));
  memset(ranges, 0, sizeof(ranges));
  memset(dlist, 0, sizeof(dlist));
  memset(srpt, 0, sizeof(srpt));
  memset(&mat, 0, sizeof(mat));

  ts[0].track_number_in_title = 1;
  ts[0].length_pts_of_track = 44640000;
  ts[1].track_number_in_title = 2;
  ts[1].length_pts_of_track = 44370000;

  /* the first program has more sectors than its share of PTS */
  /* like a packed first track that sits ahead of its chapter mark */
  ptr[0].start_sector = 0;
  ptr[0].end_sector = 1499;
  ptr[1].start_sector = 1500;
  ptr[1].end_sector = 1999;

  ranges[0].asvu_n = 1;
  ranges[0].start_value = 12;
  ranges[0].end_value = 71;
  ranges[1] = ranges[0];

  dlist[0].asv_number = 1;
  dlist[0].track_nr = 1;
  dlist[0].display_timing = 0;
  dlist[1].asv_number = 2;
  dlist[1].track_nr = 1;
  dlist[1].display_timing = 900000;
  dlist[2].asv_number = 3;
  dlist[2].track_nr = 1;
  dlist[2].display_timing = 43920000;
  dlist[3].asv_number = 4;
  dlist[3].track_nr = 2;
  dlist[3].display_timing = 0;
  dlist[4].asv_number = 5;
  dlist[4].track_nr = 2;
  dlist[4].display_timing = 900000;
  dlist[5].asv_number = 6;
  dlist[5].track_nr = 2;
  dlist[5].display_timing = 43740000;

  rec.nr_tracks = 2;
  rec.nr_pointer_records = 2;
  rec.length_pts = ts[0].length_pts_of_track + ts[1].length_pts_of_track;
  rec.atsi_track_timestamp_rows = ts;
  rec.atsi_track_pointer_rows = ptr;
  rec.ats_pg_asv_pbi_srp = ranges;
  rec.dlist = dlist;

  index_row.srp_index = 0x81;
  table.nr_titles = 1;
  table.atsi_index_rows = &index_row;
  table.atsi_title_row_tables = &rec;

  mat.asvs_nr_of_asvus = 1;
  mat.asvu_gi[0].asv_ns = 6;
  mat.asvu_gi[0].first_abs_asvn = 1;
  mat.asvu_gi[0].asvu_sa = 0;
  mat.asv_ea = 50;
  mat.asv_srpt = srpt;
  amgi.asvs_mat = &mat;

  atsi.atsi_title_table = &table;
  audio.atsi = &atsi;
  audio.amgi = &amgi;
  audio.record = 1;
  audio.program = 1;
  audio.program_last = 1;
  audio.cell = 1;
  audio.block = 0;
  audio.cell_last = 1499;
  audio.source = DVDNAV_DVDA_SOURCE_AUDIO;
  audio.still_first = 0;
  audio.still_count = 6;
  audio.still_index = 0;
  audio.still_browsed = 0;
  audio.stills = (dvd_file_t *)1;
}

int main(void) {
  uint32_t pos, len;
  uint64_t *times = NULL;
  uint64_t duration = 0;

  setup();

  check(audio_title_position(&audio, &pos, &len) && pos == 0 && len == rec.length_pts,
        "the title timeline is the PTS length, not the sector count");
  check(audio_title_current_pts(&audio) == 0,
        "slideshow time starts at the program, not the title");
  check(audio_title_elapsed_pts(&audio) == 0, "elapsed time starts at zero");
  check(audio_title_length_pts(&audio) == rec.length_pts,
        "the reported length is the title");
  check(audio_still_due(&audio) < 0, "the opening still is not due again");

  audio.block = 750;
  check(audio_title_position(&audio, &pos, &len)
        && pos == ts[0].length_pts_of_track / 2 && len == rec.length_pts,
        "position follows PTS, not the extra sectors of the first program");
  check(audio_title_current_pts(&audio) == (int64_t)ts[0].length_pts_of_track / 2,
        "slideshow time stays inside the program");
  check(audio_still_due(&audio) == 1,
        "the 10 s still is due at the midpoint");

  audio.block = 1480;
  check(audio_still_due(&audio) == 2,
        "a jump past two timings takes the latest still, not the next one");

  audio.still_index = 2;
  audio.block = 10;
  check(audio_still_due(&audio) < 0,
        "a later still does not walk backward on its own");
  check(audio_title_seek(&audio, 10), "a seek inside the first program works");
  check(audio.still_index == 0, "seeking back opens the still for that time");
  check(audio.registers.SPRM[24] == 0x0101, "SPRM 24 holds the list and still number");
  check(audio.registers.GPRM[0] == 0, "SPRM 24 does not spill into GPRM 0");
  check(audio.source == DVDNAV_DVDA_SOURCE_STILL, "that still is re-emitted");

  audio.source = DVDNAV_DVDA_SOURCE_AUDIO;
  audio.still_index = 0;
  check(audio_title_seek(&audio, ts[0].length_pts_of_track + ts[1].length_pts_of_track / 2),
        "a seek can land in the next program");
  check(audio.program == 2, "the program follows the PTS");
  check(audio.cell == 2 && audio.block == 1750, "the cell follows that program time");
  check(audio.still_index == 4, "the second program still matches that time");
  check(audio.registers.SPRM[24] == 0x0505, "SPRM 24 follows the shown still");

  setup();
  check(audio_title_seek(&audio, ts[0].length_pts_of_track),
        "a seek to a chapter mark works");
  check(audio.program == 2 && audio.block == 1500,
        "that mark is the first sector of the next program");
  check(audio_title_elapsed_pts(&audio) == (int64_t)ts[0].length_pts_of_track,
        "elapsed time at a chapter is the mark, not a sector estimate");

  setup();
  check(audio_title_seek(&audio, ts[0].length_pts_of_track - 1),
        "a seek just before a chapter mark works");
  check(audio.program == 1, "that time stays in the program that owns it");

  setup();
  audio.still_browsed = 1;
  audio.still_index = 1;
  audio.source = DVDNAV_DVDA_SOURCE_AUDIO;
  check(audio_still_due(&audio) < 0, "a browsable program does not auto-advance");
  check(audio_title_seek(&audio, 500), "a browsable seek still works");
  check(audio.still_index == 1, "a browsable seek keeps the current still");
  check(audio.source == DVDNAV_DVDA_SOURCE_STILL, "that still is sent again");

  setup();
  audio.still_browsed = 1;
  audio.still_index = 0;
  audio.still_hold = 900000;
  audio.still_since = 0;
  audio.block = 750;
  check(audio_still_due(&audio) == 1,
        "a browsable still moves on once its duration has passed");
  audio.still_since = audio_title_current_pts(&audio);
  check(audio_still_due(&audio) < 0,
        "a browsable still stays before its duration has passed");
  audio.still_since = audio_title_current_pts(&audio) + 1000;
  check(audio_still_due(&audio) < 0 && audio.still_since == audio_title_current_pts(&audio),
        "a seek back restarts the duration");
  audio.still_since = 0;
  audio.still_index = 5;
  check(audio_still_due(&audio) == 0,
        "a sequential browsable list repeats from its first picture");
  audio.still_count = 1;
  audio.still_index = 0;
  check(audio_still_due(&audio) < 0, "a list of one picture is not shown again");
  audio.still_count = 6;

  audio.still_browsed = 1;
  audio.still_index = 5;
  check(audio_still_move(&audio, 1) && audio.still_index == 0,
        "next on the last picture goes to the first");
  audio.still_index = 0;
  check(!audio_still_move(&audio, -1), "previous on the first picture is ignored");
  check(audio_still_link_move(&audio, -1) && audio.still_index == 5,
        "the previous picture link wraps to the last picture");
  audio.still_browsed = 0;
  audio.still_index = 2;
  check(!audio_still_move(&audio, 1) && audio.still_index == 2,
        "next and previous are ignored in a slideshow");

  setup();
  for(int i = 0; i < 6; i++)
    srpt[i].offset = i * 10;
  ranges[0].dmod.order = 3;
  ranges[0].dmod.timing = 1;
  ranges[1] = ranges[0];
  audio.still_order = 3;
  check(audio_title_seek(&audio, ts[0].length_pts_of_track + 10),
        "a seek into a shuffled program works");
  check(audio.still_order == 3 && audio.still_browsed == 1,
        "the program mode is read from the disc");
  {
    int seen[6] = {0};
    int again[6] = {0};

    audio.still_slot = 0;
    for(int i = 0; i < 6; i++) {
      check(audio_still_show(&audio, 1), "a shuffled still opens");
      seen[audio.still_block / 10]++;
    }
    for(int i = 0; i < 6; i++)
      check(seen[i] == 1, "a shuffle shows every still once before repeating");

    for(int i = 0; i < 6; i++) {
      check(audio_still_show(&audio, 1), "a shuffled still opens in the next round");
      again[audio.still_block / 10]++;
    }
    for(int i = 0; i < 6; i++)
      check(again[i] == 1, "the next round shows every still once again");
  }

  setup();
  for(int i = 0; i < 6; i++)
    srpt[i].offset = i * 10;
  ranges[0].dmod.order = 2;
  ranges[0].dmod.timing = 1;
  ranges[1] = ranges[0];
  check(audio_title_seek(&audio, ts[0].length_pts_of_track + 10),
        "a seek into a random program works");
  for(int i = 0; i < 20; i++) {
    check(audio_still_show(&audio, 1) && audio.still_block <= 50,
          "a random still is one of the unit's pictures");
  }

  setup();
  ts[0].first_pts_of_track = 1000;
  {
    uint8_t block[2048];
    uint32_t pts = 1000 + 12345;

    memset(block, 0, sizeof(block));
    block[2] = 0x01;
    block[3] = 0xba;
    block[16] = 0x01;
    block[17] = 0xbd;
    block[20] = 0x81;
    block[21] = 0x80;
    block[22] = 5;
    block[23] = 0x21 | ((pts >> 29) & 0x0e);
    block[24] = pts >> 22;
    block[25] = ((pts >> 14) & 0xfe) | 1;
    block[26] = pts >> 7;
    block[27] = ((pts << 1) & 0xfe) | 1;

    audio.block = 750;
    check(audio_title_current_pts(&audio) == (int64_t)ts[0].length_pts_of_track / 2,
          "without a block timestamp the time is estimated from the sectors");
    audio_title_note_block(&audio, block);
    check(audio.pts_valid && audio_title_current_pts(&audio) == 12345,
          "the time follows the audio block timestamp relative to the program start");

    block[21] = 0x00;
    audio.pts_real = 777;
    audio_title_note_block(&audio, block);
    check(audio.pts_real == 777, "a block with no timestamp leaves the time as it was");

    check(audio_title_seek(&audio, 500) && !audio.pts_valid,
          "a seek drops the timestamp until the next block");
  }

  setup();
  check(audio_title_chapter_times(&rec, &times, &duration) == 2,
        "the title has one chapter per program");
  check(duration == rec.length_pts, "chapter duration is the title length");
  check(times && times[0] == ts[0].length_pts_of_track
        && times[1] == rec.length_pts,
        "chapter times are the end of each program");
  free(times);

  printf(fails ? "%d failure(s)\n" : "ok\n", fails);
  return fails != 0;
}
