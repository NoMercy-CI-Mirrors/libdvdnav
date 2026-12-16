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

/* this test covers the down-mix tables and gains then the disc set position and the still effects */
/* it builds its own disc tables and needs no disc */

#include <stdio.h>
#include <string.h>

#include "dvdnav/dvdnav.h"
#include <dvdread/nav_types.h>

#include "vm/decoder.h"
#include "vm/vm.h"
#include "dvdnav_internal.h"
#include "audio/audio_nav.h"

#include "check.h"

static atsi_track_timestamp_t program[2];
static atsi_title_record_t record;
static atsi_title_table_t table;
static atsi_mat_t atsi_mat;
static ifo_handle_t atsi;
static amgi_mat_t amgi_mat;
static ifo_handle_t amgi;
static track_info_t rows[3];
static tracks_info_table_t titles;
static samg_chapter_t samg_rows[2];
static samg_mat_t samg;
static dvdnav_t nav;
static audio_nav_t audio;

int main(void) {
  dvdnav_dvda_downmix_t downmix;
  dvdnav_dvda_volume_t volume;
  dvdnav_dvda_effect_t effect;

  memset(&nav, 0, sizeof(nav));
  memset(&audio, 0, sizeof(audio));
  memset(program, 0, sizeof(program));
  memset(&record, 0, sizeof(record));
  memset(&table, 0, sizeof(table));
  memset(&atsi_mat, 0, sizeof(atsi_mat));
  memset(&amgi_mat, 0, sizeof(amgi_mat));
  pthread_mutex_init(&nav.vm_lock, NULL);

  program[1].prog_downmix_flags = 0x20 | 0x03;
  program[0].prog_downmix_flags = 0x10 | 0x02;
  atsi_mat.downmix_coefficients[3].zero_1 = 0x2c00;
  atsi_mat.downmix_coefficients[3].dm_coef[0].left = 0x00;
  atsi_mat.downmix_coefficients[3].dm_coef[0].right = 0xc7;
  atsi_mat.downmix_coefficients[3].dm_coef[1].left = 0xc8;
  atsi_mat.downmix_coefficients[3].dm_coef[1].right = 0xff;
  atsi_mat.downmix_coefficients[3].dm_coef[2].left = 0xfe;

  record.nr_tracks = 2;
  record.atsi_track_timestamp_rows = program;
  table.nr_titles = 1;
  table.atsi_title_row_tables = &record;
  atsi.atsi_title_table = &table;
  atsi.atsi_mat = &atsi_mat;

  amgi_mat.amg_this_volume_nr = 2;
  amgi_mat.amg_nr_of_volumes = 3;
  amgi_mat.disc_side = 1;
  amgi.amgi_mat = &amgi_mat;
  samg_rows[0].group_num = 1;
  samg_rows[0].chapter_num = 1;
  samg_rows[0].record_code = 0x80;
  samg_rows[0].timestamp_pts = 0;
  samg_rows[0].chapter_len = 900000;
  samg_rows[0].start_sector_1 = 1000;
  samg_rows[0].end_sector = 1999;
  samg_rows[1].group_num = 1;
  samg_rows[1].chapter_num = 2;
  samg_rows[1].timestamp_pts = 900000;
  samg_rows[1].start_sector_1 = 2000;
  samg_rows[1].end_sector = 2999;
  samg.nr_chapters = 2;
  samg.samg_chapters = samg_rows;
  amgi.samg_mat = &samg;
  rows[0].type_and_rank = 0x81;
  rows[0].group_property = 1;
  rows[1].type_and_rank = 0x83;
  rows[1].group_property = 5;
  titles.nr_of_titles = 2;
  titles.tracks_info = rows;
  amgi.info_table_first_sector = &titles;
  audio.title_table = 1;

  audio.atsi = &atsi;
  audio.amgi = &amgi;
  audio.record = 1;
  audio.program = 2;
  audio.source = DVDNAV_DVDA_SOURCE_AUDIO;
  nav.audio = &audio;

  check(dvdnav_get_dvda_downmix(&nav, &downmix) == DVDNAV_STATUS_OK,
        "the playing track has a down-mix");
  check(downmix.stereo_prohibited == 1, "the prohibited flag is read");
  check(downmix.valid == 1, "the table counts as valid when the invalid bit is clear");
  check(downmix.table == 3, "the table number is read");
  check(downmix.left[0] == 0, "code 0x00 is 0 dB");
  check(downmix.right[0] == -3994, "code 0xC7 is -39.94 dB");
  check(downmix.left[1] == -4014, "code 0xC8 is -40.14 dB");
  check(downmix.right[1] == DVDNAV_DVDA_DOWNMIX_MUTED, "code 0xFF is muted");
  check(downmix.left[2] == -6182, "code 0xFE is the last gain step near -61.8 dB");

  audio.program = 1;
  check(dvdnav_get_dvda_downmix(&nav, &downmix) == DVDNAV_STATUS_OK
        && downmix.valid == 0 && downmix.stereo_prohibited == 0 && downmix.table == 2,
        "another program uses its own flags");

  audio.program = 3;
  check(dvdnav_get_dvda_downmix(&nav, &downmix) == DVDNAV_STATUS_ERR,
        "a program past the last one has no down-mix");
  audio.program = 2;
  audio.source = DVDNAV_DVDA_SOURCE_MENU;
  check(dvdnav_get_dvda_downmix(&nav, &downmix) == DVDNAV_STATUS_ERR,
        "the album menu has no down-mix");

  check(dvdnav_get_dvda_volume(&nav, &volume) == DVDNAV_STATUS_OK
        && volume.volume == 2 && volume.volumes == 3 && volume.side == 1,
        "the disc set position is read");

  check(dvdnav_get_dvda_still_effect(&nav, &effect) == DVDNAV_STATUS_ERR,
        "no effect is given while no still is shown");
  audio.still_count = 1;
  audio.still_frame_ticks = 3003;
  audio.still_effect[0] = 1;
  audio.still_effect[1] = 4;
  audio.still_effect[2] = 9;
  audio.still_effect[3] = 2;
  check(dvdnav_get_dvda_still_effect(&nav, &effect) == DVDNAV_STATUS_OK
        && effect.start_mode == 1 && effect.start_ticks == 4 * 8 * 3003
        && effect.end_mode == 9 && effect.end_ticks == 2 * 8 * 3003,
        "the effect period counts in units of 8 frames");

  {
    dvdnav_dvda_simple_chapter_t chapter;

    check(dvdnav_get_dvda_simple_chapter_count(&nav) == 2, "the simple chapters are counted");
    check(dvdnav_get_dvda_simple_chapter(&nav, 0, &chapter) == DVDNAV_STATUS_OK
          && chapter.group == 1 && chapter.chapter == 1 && chapter.first_of_group
          && chapter.length_pts == 900000 && chapter.first_sector == 1000
          && chapter.last_sector == 1999, "the first simple chapter is read");
    check(dvdnav_get_dvda_simple_chapter(&nav, 1, &chapter) == DVDNAV_STATUS_OK
          && !chapter.first_of_group && chapter.start_pts == 900000,
          "the second simple chapter is not the first of its group");
    check(dvdnav_get_dvda_simple_chapter(&nav, 2, &chapter) == DVDNAV_STATUS_ERR,
          "an index past the last chapter fails");
    amgi.samg_mat = NULL;
    check(dvdnav_get_dvda_simple_chapter_count(&nav) == 0, "a disc without the table lists none");
    amgi.samg_mat = &samg;
  }

  {
    int group = 0;

    check(dvdnav_get_dvda_title_group(&nav, 2, &group) == DVDNAV_STATUS_OK && group == 3,
          "a title reports its group and not its ATS number");
    check(dvdnav_get_dvda_title_group(&nav, 3, &group) == DVDNAV_STATUS_ERR,
          "a title past the last one has no group");
  }

  nav.file = (dvd_file_t *)1;
  audio.video_vm = 1;
  audio.video_started = 0;
  check(dvdnav_reset(&nav) == DVDNAV_STATUS_ERR,
        "a reset with no path to reopen from reports the failure");
  check(nav.file == NULL && audio.video_vm == 0,
        "a reset before the video title started does not close the freed audio file");

  {
    audio_simple_t *simple = audio_simple_build(&samg, 1, 5, 0, 0);

    check(simple && simple->record.nr_tracks == 2 && simple->record.nr_pointer_records == 2,
          "every chapter of the group becomes a program");
    check(simple && simple->cells[0].start_sector == 0 && simple->cells[0].end_sector == 999
          && simple->cells[1].start_sector == 1000 && simple->cells[1].end_sector == 1999,
          "cell addresses count from the first chapter of the group");
    check(simple && simple->record.length_pts == 900000, "the title length is the sum of the chapters");
    check(simple && simple->handle.atsi_title_table == &simple->table
          && (simple->index.srp_index & 0x7f) == 5 && (simple->index.srp_index & 0x80),
          "the stand-in title set answers for the requested title");
    audio_simple_free(simple);

    simple = audio_simple_build(&samg, 1, 2, 1, 1);
    check(simple && simple->record.nr_tracks == 1 && simple->cells[0].start_sector == 0
          && simple->cells[0].end_sector == 999 && simple->programs[0].first_pts_of_track == 900000,
          "skipping chapters starts the title at a later chapter");
    audio_simple_free(simple);

    check(audio_simple_build(&samg, 2, 1, 0, 0) == NULL, "a group with no chapters gives nothing");
    check(audio_simple_build(&samg, 1, 1, 5, 0) == NULL, "skipping past the last chapter gives nothing");
    check(audio_simple_build(NULL, 1, 1, 0, 0) == NULL, "a disc without the table gives nothing");
  }

  nav.audio = NULL;
  check(dvdnav_get_dvda_downmix(&nav, &downmix) == DVDNAV_STATUS_ERR
        && dvdnav_get_dvda_volume(&nav, &volume) == DVDNAV_STATUS_ERR
        && dvdnav_get_dvda_still_effect(&nav, &effect) == DVDNAV_STATUS_ERR
        && dvdnav_get_dvda_simple_chapter_count(&nav) == 0,
        "a DVD-Video handle refuses all four");

  printf(fails ? "%d failure(s)\n" : "ok\n", fails);
  return fails != 0;
}
