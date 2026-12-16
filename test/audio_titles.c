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

/* this test covers title and group and track numbering of the audio zone */
/* it builds its own disc tables and needs no disc */

#include <stdio.h>
#include <string.h>

#include <dvdread/ifo_types.h>
#include <dvdread/nav_types.h>

#include "audio/audio_nav.h"

#include "check.h"

int main(void) {
  int program;
  /* row 0 is a spacer then ranks 2 and 1 and 3 out of order */
  track_info_t rows[4];
  tracks_info_table_t table;
  ifo_handle_t amgi;
  audio_nav_t audio;

  memset(rows, 0, sizeof(rows));
  memset(&table, 0, sizeof(table));
  memset(&amgi, 0, sizeof(amgi));
  memset(&audio, 0, sizeof(audio));

  rows[0].type_and_rank = 0x00;
  rows[1].type_and_rank = 0x82;
  rows[1].nr_chapters_in_title = 9;
  rows[2].type_and_rank = 0x81;
  rows[2].nr_chapters_in_title = 5;
  rows[3].type_and_rank = 0x83;
  rows[3].nr_chapters_in_title = 1;

  table.nr_of_titles = 4;
  table.tracks_info = rows;
  amgi.info_table_first_sector = &table;
  audio.amgi = &amgi;
  audio.title_table = 1;

  check(audio_nav_title_count(&audio) == 3, "the spacer row is not a title");
  check(audio_nav_part_count(&audio, 1) == 9, "title 1 is the first real row");
  check(audio_nav_part_count(&audio, 2) == 5, "title 2 is the second real row");
  check(audio_nav_part_count(&audio, 0) == 0, "title 0 has no parts");
  check(audio_nav_part_count(&audio, 4) == 0, "a title past the end has no parts");

  check(audio_nav_disc_title(&audio, 1, 1) == 2, "rank 1 maps to row 2");
  check(audio_nav_disc_title(&audio, 2, 1) == 1, "rank 2 maps to row 1");
  check(audio_nav_disc_title(&audio, 3, 1) == 3, "rank 3 maps to row 3");

  check(audio_nav_disc_title(&audio, 9, 1) == 9, "an unknown rank is passed back");

  check(audio_nav_disc_title(&audio, 3, 99) == 3, "an overlong part still maps");

  {
    track_info_t att_rows[4];
    track_info_t aott_rows[1];
    tracks_info_table_t att, aott;

    memset(att_rows, 0, sizeof(att_rows));
    memset(aott_rows, 0, sizeof(aott_rows));
    memset(&att, 0, sizeof(att));
    memset(&aott, 0, sizeof(aott));

    att_rows[0].type_and_rank = 0xc1;
    att_rows[0].group_property = 1;
    att_rows[0].title_property = 1;
    att_rows[0].nr_chapters_in_title = 15;
    att_rows[1].type_and_rank = 0x43;
    att_rows[1].group_property = 1;
    att_rows[1].title_property = 1;
    att_rows[1].nr_chapters_in_title = 9;
    att_rows[2].type_and_rank = 0x46;
    att_rows[2].group_property = 4;
    att_rows[2].title_property = 1;
    att_rows[2].nr_chapters_in_title = 9;
    att.nr_of_titles = 3;
    att.tracks_info = att_rows;

    aott_rows[0].type_and_rank = 0x81;
    aott_rows[0].group_property = 1;
    aott_rows[0].title_property = 1;
    aott_rows[0].nr_chapters_in_title = 15;
    aott.nr_of_titles = 1;
    aott.tracks_info = aott_rows;

    amgi.info_table_first_sector = &att;
    amgi.info_table_second_sector = &aott;
    audio.amgi = &amgi;
    audio.title_table = 2;

    check(audio_nav_titles_are_aott(&audio), "the AOTT table gives the titles");
    check(audio_nav_title_count(&audio) == 1, "AOTT does not count video titles");
    check(audio_nav_title(&audio, 2) == NULL, "there is no second AOTT title");
    check(audio_nav_title_is_audio(audio_nav_call_title(&audio, 1, 1, &program)),
          "rank 1 is still an audio call");
    check(!audio_nav_title_is_audio(audio_nav_call_title(&audio, 6, 1, &program)),
          "rank 6 is a video call");
    check(audio_nav_call_title(&audio, 6, 1, &program)->group_property == 4,
          "that call names video titleset 4");
    check(audio_nav_call_title(&audio, 9, 1, &program) == NULL,
          "an unknown call rank is not a title");

    audio.video = (dvd_reader_t *)1;
    check(audio_title_call(&audio, 6, 1) == AUDIO_STEP_AGAIN,
          "a video call starts the video machine");
    check(audio.title == 6, "that call keeps ATT rank 6");
    check(audio.source == DVDNAV_DVDA_SOURCE_VIDEO, "the source is video");
    check(audio.video_vm == 1, "the video machine is flagged");
    audio.video = NULL;
  }

  {
    track_info_t att_rows[2];
    tracks_info_table_t att, aott;

    memset(att_rows, 0, sizeof(att_rows));
    memset(&att, 0, sizeof(att));
    memset(&aott, 0, sizeof(aott));
    att_rows[0].type_and_rank = 0x41;
    att_rows[0].nr_chapters_in_title = 1;
    att_rows[1].type_and_rank = 0xc2;
    att_rows[1].nr_chapters_in_title = 13;
    att.nr_of_titles = 2;
    att.tracks_info = att_rows;
    amgi.info_table_first_sector = &att;
    amgi.info_table_second_sector = &aott;
    audio.amgi = &amgi;
    audio.title_table = 2;
    check(audio_nav_title_count(&audio) == 1,
          "an empty AOTT falls back to ATT audio");
    check(!audio_nav_titles_are_aott(&audio), "that fallback uses the ATT table");
    check(audio_nav_part_count(&audio, 1) == 13,
          "that fallback title is the audio row");
    check(!audio_nav_title_is_audio(audio_nav_call_title(&audio, 1, 1, &program)),
          "ATT rank 1 remains a video call");
  }

  audio.amgi = &amgi;
  audio.title_table = 1;
  amgi.info_table_first_sector = &table;
  rows[0].type_and_rank = 0x43;
  check(audio_nav_title_count(&audio) == 3, "a video spacer is not a title");
  rows[0].type_and_rank = 0x00;

  audio.amgi = NULL;
  check(audio_nav_title_count(&audio) == 0, "no table means no titles");
  check(audio_nav_disc_title(&audio, 2, 1) == 2, "no table passes the rank back");

  audio.source = DVDNAV_DVDA_SOURCE_AUDIO;
  audio.title = 1;
  audio.program = 9;
  audio.aob = (dvd_file_t *)1;
  check(audio_nav_move(&audio, 1) == 0, "next on the last part is refused");
  check(audio.aob == (dvd_file_t *)1 && audio.title == 1,
        "a refused next part leaves the playing track alone");
  audio.program = 1;
  check(audio_nav_move(&audio, -1) == 0, "previous on the first part is refused");
  check(audio.aob == (dvd_file_t *)1, "a refused previous part leaves the track alone");
  audio.aob = NULL;

  {
    /* two groups the second of which holds two titles of 8 and 1 programs */
    track_info_t grp[4];
    tracks_info_table_t gtable;
    ifo_handle_t gamgi;
    audio_nav_t g;
    int title;
    const track_info_t *row;

    memset(grp, 0, sizeof(grp));
    memset(&gtable, 0, sizeof(gtable));
    memset(&gamgi, 0, sizeof(gamgi));
    memset(&g, 0, sizeof(g));

    grp[0].type_and_rank = 0x81;
    grp[0].group_property = 1;
    grp[0].nr_chapters_in_title = 9;
    grp[1].type_and_rank = 0x82;
    grp[1].group_property = 1;
    grp[1].nr_chapters_in_title = 8;
    grp[2].type_and_rank = 0xc2;
    grp[2].group_property = 1;
    grp[2].nr_chapters_in_title = 1;
    grp[3].type_and_rank = 0xc3;
    grp[3].group_property = 2;
    grp[3].nr_chapters_in_title = 2;
    gtable.nr_of_titles = 4;
    gtable.tracks_info = grp;
    gamgi.info_table_first_sector = &gtable;
    g.amgi = &gamgi;
    g.title_table = 1;

    check(audio_nav_title_group(&grp[2]) == 2,
          "the group is the low nibble and not the ATS number");
    check(audio_nav_title_returns_to_menu(&grp[2]) && !audio_nav_title_returns_to_menu(&grp[1]),
          "the return to menu bit is bit 6");
    check(audio_nav_group_track(&g, 3, 1) == 9, "the bonus title follows the eight tracks");
    check(audio_nav_group_track(&g, 2, 8) == 8, "the last track of the first title");
    check(audio_nav_locate_track(&g, 2, 9, &title, &program)
          && title == 3 && program == 1, "track 9 is the first program of the next title");
    check(audio_nav_locate_track(&g, 3, 8, &title, &program)
          && title == 2 && program == 8, "a track of an earlier title of the group");
    check(!audio_nav_locate_track(&g, 2, 10, &title, &program),
          "a track past the group is refused");
    check(!audio_nav_locate_track(&g, 1, 10, &title, &program),
          "a track does not reach into another group");
    check(audio_nav_next_in_group(&g, 2) == 3, "the next title of the group");
    check(audio_nav_next_in_group(&g, 3) == 0, "the last title of a group has no next");
    check(audio_nav_next_in_group(&g, 1) == 0, "a group of one title has no next");

    row = audio_nav_call_title(&g, 2, 9, &program);
    check(row == &grp[2] && program == 1, "a jump to track 9 of group 2 lands in the bonus title");
    row = audio_nav_call_title(&g, 2, 3, &program);
    check(row == &grp[1] && program == 3, "a jump to track 3 of group 2 stays in its first title");

    g.source = DVDNAV_DVDA_SOURCE_AUDIO;
    g.title = 2;
    g.program = 4;
    g.button = 3;
    audio_nav_resume_store(&g);
    check(g.resume_valid && g.resume_title == 2 && g.resume_program == 4 && g.resume_button == 3,
          "a menu call keeps the track and the button");
    g.source = DVDNAV_DVDA_SOURCE_MENU;
    g.title = 0;
    audio_nav_resume_store(&g);
    check(g.resume_title == 2, "a menu call from the menu keeps the earlier track");
    g.resume_valid = 0;
    check(!audio_nav_resume(&g), "resume without a stored track is refused");
  }

  printf(fails ? "%d failure(s)\n" : "ok\n", fails);
  return fails != 0;
}
