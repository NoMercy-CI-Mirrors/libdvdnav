/*
 * Copyright (C) 2026 VideoLAN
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

/* PGCs and links that a valid disc would not have must not be followed */

#include <pthread.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <dvdread/ifo_types.h>
#include <dvdread/ifo_read.h>

#include "dvdnav/dvdnav.h"
#include "vm/decoder.h"
#include "vm/vm.h"
#include "vm/getset.h"
#include "dvdnav_internal.h"

#include "check.h"

/* The tables are allocated so that the sanitizers see reads outside of them */
static cell_playback_t *cells;
static pgc_program_map_t *program_map;
static vm_cmd_t pre_cmd;
static pgc_command_tbl_t commands;
static pgc_t pgc;
static vmgi_mat_t vmgi_mat;
static ifo_handle_t vmgi;
static vm_t vm;

static void setup(uint8_t sub, uint8_t op) {
  memset(&pre_cmd, 0, sizeof(pre_cmd));
  pre_cmd.bytes[0] = 0x20;
  pre_cmd.bytes[1] = sub;
  pre_cmd.bytes[7] = op;

  memset(&commands, 0, sizeof(commands));
  commands.nr_of_pre = 1;
  commands.pre_cmds = &pre_cmd;

  memset(&pgc, 0, sizeof(pgc));
  pgc.nr_of_cells = 4;
  pgc.nr_of_programs = 1;
  pgc.cell_playback = cells;
  pgc.program_map = program_map;
  pgc.command_tbl = &commands;

  memset(&vmgi, 0, sizeof(vmgi));
  vmgi.ifo_format = IFO_VIDEO;
  vmgi.vmgi_mat = &vmgi_mat;
  vmgi.first_play_pgc = &pgc;

  memset(&vm, 0, sizeof(vm));
  vm.vmgi = &vmgi;
  vm.state.domain = DVD_DOMAIN_FirstPlay;
  vm.state.AGL_REG = 1;
}

/* title set 1 with one title, whose only part is in a PGC that does not exist */
static void check_failed_jump(void) {
  static ptt_info_t ptt = { 7, 1 };
  static ttu_t ttu = { 1, &ptt };
  static vts_ptt_srpt_t vts_ptt_srpt;
  static title_info_t title;
  static tt_srpt_t tt_srpt;
  static pgcit_t pgcit;
  static ifo_handle_t vtsi;
  dvd_state_t before;

  title.title_set_nr = 1;
  title.vts_ttn = 1;
  tt_srpt.nr_of_srpts = 1;
  tt_srpt.title = &title;
  vts_ptt_srpt.nr_of_srpts = 1;
  vts_ptt_srpt.title = &ttu;
  vtsi.vts_ptt_srpt = &vts_ptt_srpt;
  vtsi.vts_pgcit = &pgcit;

  setup(0x07, 2);
  vmgi.tt_srpt = &tt_srpt;
  vm.state.domain = DVD_DOMAIN_VTSMenu;
  vm.state.vtsN = 1;
  vm.state.pgc = &pgc;
  before = vm.state;
  check(!set_VTS_PTT(&vm, 1, 1, 1), "no jump without a title set");
  vm.vtsi = &vtsi;
  check(!set_VTS_PTT(&vm, 1, 1, 1) && !set_VTS_PTT(&vm, 1, 2, 1), "no jump to a missing PGC or title");
  check(!set_VTS_PROG(&vm, 1, 1, 7, 1), "no jump to a program of a missing PGC");
  check(vm.vtsi == &vtsi && vm.state.domain == before.domain && vm.state.pgc == before.pgc &&
        !memcmp(vm.state.registers.SPRM, before.registers.SPRM, sizeof(before.registers.SPRM)),
        "a failed jump leaves the VM where it was");
}

/* links are followed or stop the VM in domains that should not have them */
static void check_link_domains(void) {
  static const uint8_t links[][8] = {
    { 0x20, 0x05, 0, 0, 0, 0, 0, 1 },    /* LinkPTTN 1 */
    { 0x30, 0x03, 0, 0, 0, 1, 0, 0 },    /* JumpVTS_TT 1 */
    { 0x30, 0x05, 0, 1, 0, 1, 0, 0 },    /* JumpVTS_PTT 1:1 */
    { 0x30, 0x06, 0, 0, 0, 0x83, 0, 0 }, /* JumpSS VTSM, current title set */
    { 0x30, 0x08, 0, 0, 0, 0x83, 0, 0 }, /* CallSS VTSM */
    { 0x30, 0x06, 0, 0, 0, 0x42, 0, 0 }, /* JumpSS VMGM menu */
    { 0x30, 0x06, 0, 1, 0, 0xc0, 0, 0 }, /* JumpSS VMGM PGC */
  };
  static const DVDDomain_t domains[] = {
    DVD_DOMAIN_FirstPlay, DVD_DOMAIN_VTSTitle, DVD_DOMAIN_VMGM, DVD_DOMAIN_VTSMenu
  };
  vm_cmd_t cmd;

  for(size_t d = 0; d < sizeof(domains) / sizeof(domains[0]); d++) {
    for(size_t i = 0; i < sizeof(links) / sizeof(links[0]); i++) {
      setup(0x07, 2);
      vm.state.domain = domains[d];
      vm.state.vtsN = -1;
      vm.state.pgc = &pgc;
      memcpy(cmd.bytes, links[i], sizeof(cmd.bytes));
      vm_exec_cmd(&vm, &cmd);
      check(vm.stopped, "a link to a domain without PGCs stops");
    }
  }

  setup(0x07, 2);
  vm.state.domain = DVD_DOMAIN_VMGM;
  vm.state.pgc = &pgc;
  vm.state.rsm_vtsN = 3;
  vm.state.rsm_pgcN = 4;
  memset(&cmd, 0, sizeof(cmd));
  cmd.bytes[0] = 0x30;
  cmd.bytes[1] = 0x08;                   /* CallSS FP */
  check(vm_exec_cmd(&vm, &cmd) && vm.state.domain == DVD_DOMAIN_FirstPlay, "CallSS in a menu is followed");
  check(vm.state.rsm_vtsN == 3 && vm.state.rsm_pgcN == 4, "and keeps the resume information of the title");
}

/* libdvdread gives entries with the same start byte the same PGC */
static void check_shared_pgc(void) {
  static pgci_srp_t srp[2];
  static pgcit_t pgcit;
  static ifo_handle_t vtsi;

  setup(0x07, 2);
  srp[0].pgc = srp[1].pgc = &pgc;
  pgcit.nr_of_pgci_srp = 2;
  pgcit.pgci_srp = srp;
  vtsi.vts_pgcit = &pgcit;
  vm.vtsi = &vtsi;
  vm.state.domain = DVD_DOMAIN_VTSTitle;
  check(set_PGCN(&vm, 2) && get_PGCN(&vm) == 2, "the second entry of a shared PGC keeps its number");
  check(set_PGCN(&vm, 1) && get_PGCN(&vm) == 1, "and so does the first");
}

/* numbers one below the first entry of a table */
static void check_number_zero(void) {
  static title_info_t *title;
  static tt_srpt_t tt_srpt;
  static pgcit_t pgcit;
  static pgci_lu_t lu;
  static pgci_ut_t pgci_ut;
  int current, available, menu;

  setup(0x07, 1);
  cells[0].block_mode = 1;
  cells[0].block_type = 1;
  vm.state.AGL_REG = 0;
  check(vm_start(&vm) == 1 && vm.state.cellN == 1, "angle 0 plays the first cell of the block");
  cells[0].block_mode = 0;
  cells[0].block_type = 0;

  title = calloc(1, sizeof(*title));
  if(!title)
    exit(1);
  tt_srpt.nr_of_srpts = 1;
  tt_srpt.title = title;
  vmgi.tt_srpt = &tt_srpt;
  vm.state.domain = DVD_DOMAIN_VTSTitle;
  vm.state.TTN_REG = 0;
  vm_get_angle_info(&vm, &current, &available);
  check(current == 1 && available == 1, "title 0 has one angle");
  free(title);

  lu.pgcit = &pgcit;
  pgci_ut.nr_of_lus = 1;
  pgci_ut.lu = &lu;
  vmgi.pgci_ut = &pgci_ut;
  vm.state.domain = DVD_DOMAIN_VMGM;
  vm.state.pgcN = 0;
  check(!vm_get_current_menu(&vm, &menu), "PGC 0 is no menu");
  vm.state.pgcN = 1;
  check(!vm_get_current_menu(&vm, &menu), "nor is one past the end");
}

static void check_searches(dvdnav_t *nav, const char *what) {
  uint32_t pos, len;

  check(dvdnav_time_search(nav, 0) == DVDNAV_STATUS_ERR, what);
  check(dvdnav_jump_to_sector_by_time(nav, 0, JUMP_MODE_TIME_DEFAULT) == DVDNAV_STATUS_ERR, what);
  check(dvdnav_get_position(nav, &pos, &len) == DVDNAV_STATUS_ERR, what);
  check(dvdnav_sector_search(nav, 0, SEEK_SET) == DVDNAV_STATUS_ERR, what);
}

static void check_stream_numbers(dvdnav_t *nav) {
  static ifo_handle_t vtsi;
  audio_attr_t audio;
  subp_attr_t spu;
  DVDDomain_t domain = vm.state.domain;

  vtsi.vtsi_mat = calloc(1, sizeof(*vtsi.vtsi_mat));
  if(!vtsi.vtsi_mat)
    exit(1);
  vtsi.vtsi_mat->vts_audio_attr[7].lang_type = 1;
  vtsi.vtsi_mat->vts_audio_attr[7].lang_code = 0x656e;
  vtsi.vtsi_mat->vts_subp_attr[31].type = 1;
  vtsi.vtsi_mat->vts_subp_attr[31].lang_code = 0x6465;
  vm.vtsi = &vtsi;
  vm.state.domain = DVD_DOMAIN_VTSTitle;

  check(dvdnav_audio_stream_to_lang(nav, 7) == 0x656e, "the last audio stream has a language");
  check(dvdnav_spu_stream_to_lang(nav, 31) == 0x6465, "and so has the last subpicture stream");
  check(dvdnav_audio_stream_to_lang(nav, 8) == 0xffff && dvdnav_audio_stream_format(nav, 8) == 0xffff &&
        dvdnav_audio_stream_channels(nav, 8) == 0xffff && dvdnav_spu_stream_to_lang(nav, 32) == 0xffff,
        "streams past the last have nothing");
  check(dvdnav_get_audio_attr(nav, 8, &audio) == DVDNAV_STATUS_ERR &&
        dvdnav_get_spu_attr(nav, 32, &spu) == DVDNAV_STATUS_ERR, "nor any attributes");

  free(vtsi.vtsi_mat);
  vm.vtsi = NULL;
  vm.state.domain = domain;
}

int main(void) {
  static dvdnav_t nav;
  uint32_t pos, len;

  cells = calloc(4, sizeof(*cells));
  program_map = calloc(1, sizeof(*program_map));
  if(!cells || !program_map)
    return 1;
  for(int i = 0; i < 4; i++) {
    cells[i].first_sector = 100 * i;
    cells[i].last_sector = 100 * i + 99;
  }
  program_map[0] = 1;

  setup(0x07, 2);
  check(vm_start(&vm) == 1 && vm.state.cellN == 2, "LinkCN goes to a valid cell");
  vm_get_next_cell(&vm);
  check(!vm.stopped && vm.state.cellN == 3, "and playback goes on from there");

  setup(0x07, 0);
  vm_start(&vm);
  vm_get_next_cell(&vm);
  check(vm.stopped, "leaving cell 0 stops without a next PGC");

  setup(0x07, 200);
  vm_start(&vm);
  vm_get_next_cell(&vm);
  check(vm.stopped, "leaving a cell past the end stops without a next PGC");

  setup(0x07, 2);
  pgc.program_map = NULL;
  check(vm_start(&vm) == 0, "LinkCN in a PGC without a program map stops");

  setup(0x01, 0x0a);
  check(vm_start(&vm) == 0, "LinkNextPGC without a next PGC stops");
  setup(0x01, 0x0b);
  check(vm_start(&vm) == 0, "LinkPrevPGC without a previous PGC stops");
  setup(0x01, 0x0c);
  check(vm_start(&vm) == 0, "LinkGoUpPGC without a go up PGC stops");
  setup(0x01, 0x09);
  check(vm_start(&vm) == 0, "a PGC that links to itself stops");

  check_failed_jump();
  check_link_domains();
  check_shared_pgc();
  check_number_zero();

  pthread_mutex_init(&nav.vm_lock, NULL);
  nav.vm = &vm;
  nav.started = 1;
  setup(0x07, 2);
  vm.state.pgc = &pgc;
  nav.position_current.domain = vm.state.domain;

  vm.state.cellN = 2;
  vm.state.pgN = 1;
  nav.vobu.vobu_start = 110;
  check(dvdnav_get_position(&nav, &pos, &len) == DVDNAV_STATUS_OK && pos == 110 && len == 400,
        "the position is found in a valid program");

  check_stream_numbers(&nav);

  vm.state.pgN = 200;
  check_searches(&nav, "no search in a program past the end");
  vm.state.pgN = 0;
  check_searches(&nav, "no search in program 0");
  vm.state.pgN = 1;
  pgc.program_map = NULL;
  check_searches(&nav, "no search without a program map");
  pgc.program_map = program_map;
  pgc.cell_playback = NULL;
  check_searches(&nav, "no search without cells");
  check(dvdnav_get_position_in_title(&nav, &pos, &len) == DVDNAV_STATUS_ERR,
        "no position in the title without cells");

  pthread_mutex_destroy(&nav.vm_lock);
  free(program_map);
  free(cells);
  return fails != 0;
}
