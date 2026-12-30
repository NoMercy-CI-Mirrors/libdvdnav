/*
 * Copyright (C) 2026 Saifelden Mohamed Ismail, VideoLAN
 *
 * This file is part of libdvdnav, a DVD navigation library.
 *
 * libdvdnav is free software; you can redistribute it and/or modify
 * it under the terms of the GNU Lesser General Public License as published
 * by the Free Software Foundation; either version 2.1 of the License, or
 * (at your option) any later version.
 *
 * libdvdnav is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU Lesser General Public License for more details.
 *
 * You should have received a copy of the GNU Lesser General Public License
 * along with libdvdnav; if not, write to the Free Software
 * Foundation, Inc., 51 Franklin Street, Fifth Floor, Boston, MA  02110-1301  USA
 */

#include <stdio.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

#include <dvdread/ifo_types.h>
#include <dvdread/nav_types.h>

#include "audio/audio_nav.h"

#include "check.h"

static vm_cmd_t link_cmd(uint8_t sub, uint8_t op) {
  vm_cmd_t out;

  memset(&out, 0, sizeof(out));
  out.bytes[0] = 0x20;
  out.bytes[1] = sub;
  out.bytes[7] = op;
  return out;
}

static cell_playback_t cells[4];
static uint8_t map[2] = { 1, 2 };
static uint8_t map_one[1] = { 1 };
static vm_cmd_t post_cmd[1];
static pgc_command_tbl_t tbl;
static vm_cmd_t last_cmd[1];
static pgc_command_tbl_t last_tbl;
static pgc_t pgcs[3];
static pgci_srp_t srp[3];
static pgcit_t pgcit;
static pgci_lu_t lu;
static pgci_ut_t ut;
static ifo_handle_t amgi;
static audio_nav_t audio;

static void walk(char *out, int steps) {
  uint32_t sector;

  for(int i = 0; i < 400 && steps > 0; i++) {
    switch(audio_menu_step(&audio, &sector)) {
    case AUDIO_STEP_BLOCK:
      out += sprintf(out, "B%u ", sector);
      steps--;
      break;
    case AUDIO_STEP_AGAIN:
      break;
    case AUDIO_STEP_STILL:
      out += sprintf(out, "S ");
      return;
    case AUDIO_STEP_STOP:
      out += sprintf(out, "X ");
      break;
    default:
      out += sprintf(out, "E ");
      break;
    }
  }
}

/* the machine of the menu borrows the manager */
static void reset(audio_nav_t *audio) {
  if(audio->vm) {
    audio->vm->vmgi = NULL;
    vm_free_vm(audio->vm);
  }
  memset(audio, 0, sizeof(*audio));
}

int main(void) {
  char trace[2048] = "";
  pci_t pci;

  cells[0].first_sector = 10;
  cells[0].last_sector = 11;
  cells[1].first_sector = 20;
  cells[1].last_sector = 20;
  cells[2].first_sector = 30;
  cells[2].last_sector = 30;
  cells[3].first_sector = 40;
  cells[3].last_sector = 40;

  post_cmd[0] = link_cmd(0x04, 3);
  tbl.nr_of_post = 1;
  tbl.post_cmds = post_cmd;

  pgcs[0].nr_of_programs = 2;
  pgcs[0].nr_of_cells = 2;
  pgcs[0].program_map = map;
  pgcs[0].cell_playback = &cells[0];
  pgcs[0].next_pgc_nr = 2;
  pgcs[1].nr_of_programs = 1;
  pgcs[1].nr_of_cells = 1;
  pgcs[1].program_map = map_one;
  pgcs[1].cell_playback = &cells[2];
  pgcs[1].command_tbl = &tbl;
  pgcs[2].nr_of_programs = 1;
  pgcs[2].nr_of_cells = 1;
  pgcs[2].program_map = map_one;
  pgcs[2].cell_playback = &cells[3];

  last_cmd[0] = link_cmd(0x01, 0x0a);
  last_tbl.nr_of_post = 1;
  last_tbl.post_cmds = last_cmd;
  pgcs[2].command_tbl = &last_tbl;

  for(int i = 0; i < 3; i++)
    srp[i].pgc = &pgcs[i];
  pgcit.nr_of_pgci_srp = 3;
  pgcit.pgci_srp = srp;
  lu.pgcit = &pgcit;
  ut.nr_of_lus = 1;
  ut.lu = &lu;
  amgi.ifo_format = IFO_AUDIO;
  amgi.amgm_pgci_ut = &ut;
  audio.amgi = &amgi;
  audio.source = DVDNAV_DVDA_SOURCE_MENU;

  audio_menu_open_page(&audio, 1);
  walk(trace, 7);
  check(!strcmp(trace, "B10 B11 B20 B30 B40 B10 B11 "),
        "pages run in order and the end of the chain starts the first page again");

  reset(&audio);
  audio.amgi = &amgi;
  audio.source = DVDNAV_DVDA_SOURCE_MENU;
  audio_menu_open_page(&audio, 3);
  trace[0] = 0;
  walk(trace, 4);
  check(!strcmp(trace, "B40 B10 B11 B20 "),
        "a link to a missing next page falls back to the first page");

  last_cmd[0] = link_cmd(0x01, 0x09);
  last_tbl.nr_of_pre = 1;
  last_tbl.pre_cmds = last_cmd;
  last_tbl.nr_of_post = 0;
  reset(&audio);
  audio.amgi = &amgi;
  audio.source = DVDNAV_DVDA_SOURCE_MENU;
  audio_menu_open_page(&audio, 3);
  trace[0] = 0;
  walk(trace, 1);
  check(strchr(trace, 'E') && !strchr(trace, 'B'), "a page that links to itself ends in an error");

  reset(&audio);
  audio.amgi = &amgi;
  audio.source = DVDNAV_DVDA_SOURCE_MENU;
  audio_menu_open_page(&audio, 1);
  trace[0] = 0;
  walk(trace, 1);
  memset(&pci, 0, sizeof(pci));
  pci.hli.hl_gi.hli_ss = 1;
  pci.hli.hl_gi.btn_ns = 2;
  pci.hli.btnit[1].cmd = link_cmd(0x01, 0x02);
  pci.hli.btnit[1].cmd.bytes[6] = 0x08;
  audio_menu_start_button(&audio, &pci);
  audio_menu_select(&audio, 2);
  check(audio_menu_activate(&audio, &pci), "a button with a command activates");
  check(!audio_menu_accepts_buttons(&audio), "no button is taken until the link ran");
  trace[0] = 0;
  walk(trace, 1);
  check(!strcmp(trace, "B20 "), "the next cell command moves to the second cell");
  check(audio.button == 2 && audio.registers.SPRM[8] == (2 << 10),
        "the button of the link is selected");

  reset(&audio);
  audio.amgi = &amgi;
  audio.source = DVDNAV_DVDA_SOURCE_MENU;
  pgcs[1].goup_pgc_nr = 1;
  audio_menu_open_page(&audio, 2);
  check(audio_menu_go_up(&audio) && audio.page == 1, "go up opens its page");
  pgcs[1].goup_pgc_nr = 0;
  audio_menu_open_page(&audio, 2);
  check(!audio_menu_go_up(&audio) && audio.page == 2, "a missing go up page stays put");
  pgcs[1].goup_pgc_nr = 9;
  check(!audio_menu_go_up(&audio) && audio.page == 2, "a go up page past the last is refused");

  reset(&audio);
  return fails != 0;
}
