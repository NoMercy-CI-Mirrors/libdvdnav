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

/* this test covers PrevPG_Search and NextPG_Search inside an album menu page and across pages */
/* it builds its own disc tables and needs no disc */

#include <stdio.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

#include <dvdread/ifo_types.h>
#include <dvdread/nav_types.h>

#include "audio/audio_nav.h"

#include "check.h"

static cell_playback_t cells[2];
static uint8_t map[2] = { 1, 2 };
static uint8_t map_one[1] = { 1 };
static pgc_t pgcs[2];
static pgci_srp_t srp[2];
static pgcit_t pgcit;
static pgci_lu_t lu;
static pgci_ut_t ut;
static ifo_handle_t amgi;
static audio_nav_t audio;

int main(void) {
  cells[0].first_sector = 0;
  cells[0].last_sector = 99;
  cells[1].first_sector = 100;
  cells[1].last_sector = 199;

  pgcs[0].nr_of_programs = 2;
  pgcs[0].nr_of_cells = 2;
  pgcs[0].program_map = map;
  pgcs[0].cell_playback = cells;
  pgcs[0].next_pgc_nr = 2;
  pgcs[1].nr_of_programs = 1;
  pgcs[1].nr_of_cells = 1;
  pgcs[1].program_map = map_one;
  pgcs[1].cell_playback = cells;
  pgcs[1].prev_pgc_nr = 1;

  srp[0].pgc = &pgcs[0];
  srp[1].pgc = &pgcs[1];
  pgcit.nr_of_pgci_srp = 2;
  pgcit.pgci_srp = srp;
  lu.pgcit = &pgcit;
  ut.nr_of_lus = 1;
  ut.lu = &lu;
  amgi.ifo_format = IFO_AUDIO;
  amgi.amgm_pgci_ut = &ut;
  audio.amgi = &amgi;
  audio.source = DVDNAV_DVDA_SOURCE_MENU;
  audio.page = 1;
  audio.cell = 1;

  check(audio_menu_move_page(&audio, -1) == 0, "previous on the first program of the first page is ignored");
  check(audio_menu_move_page(&audio, 1) && audio.page == 1 && audio.cell == 2,
        "next steps to the second program of the same page");
  check(audio_menu_move_page(&audio, -1) && audio.page == 1 && audio.cell == 1,
        "previous steps back to the first program of the same page");
  audio.cell = 2;
  check(audio_menu_move_page(&audio, 1) && audio.page == 2,
        "next on the last program goes to the next page");
  check(audio_menu_move_page(&audio, 1) == 0, "next on the last program of the last page is ignored");
  check(audio_menu_move_page(&audio, -1) && audio.page == 1,
        "previous on the first program goes to the previous page");

  audio_menu_select(&audio, 3);
  check(audio.button == 3 && audio.registers.SPRM[8] == (3 << 10),
        "the selected button is mirrored in SPRM 8");

  return fails != 0;
}
