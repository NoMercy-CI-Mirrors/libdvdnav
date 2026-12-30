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

#include <pthread.h>
#include <stdio.h>
#include <stdint.h>
#include <string.h>

#include <dvdread/ifo_types.h>

#include "dvdnav/dvdnav.h"
#include "vm/decoder.h"
#include "vm/vm.h"
#include "dvdnav_internal.h"

#include "check.h"

static vm_cmd_t link_cmd(uint8_t sub, uint8_t op) {
  vm_cmd_t out;

  memset(&out, 0, sizeof(out));
  out.bytes[0] = 0x20;
  out.bytes[1] = sub;
  out.bytes[7] = op;
  return out;
}

static void check_go_up(vm_t *vm, pgc_t *above) {
  static dvdnav_t nav;
  static pgci_srp_t srp;
  static pgcit_t pgcit;
  static pgci_lu_t lu;
  static pgci_ut_t pgci_ut;
  static ifo_handle_t vmgi;
  static pgc_t menu;

  srp.pgc = above;
  pgcit.nr_of_pgci_srp = 1;
  pgcit.pgci_srp = &srp;
  lu.pgcit = &pgcit;
  pgci_ut.nr_of_lus = 1;
  pgci_ut.lu = &lu;
  vmgi.ifo_format = IFO_VIDEO;
  vmgi.pgci_ut = &pgci_ut;
  vm->vmgi = &vmgi;
  vm->state.domain = DVD_DOMAIN_VMGM;
  vm->state.pgc = &menu;
  vm->hop_channel = 1;
  pthread_mutex_init(&nav.vm_lock, NULL);
  nav.vm = vm;
  nav.position_current.still = 0xff;

  check(dvdnav_go_up(&nav) == DVDNAV_STATUS_ERR && nav.position_current.still == 0xff,
        "a menu without a go up PGC stays in its still frame");
  menu.goup_pgc_nr = 1;
  check(dvdnav_go_up(&nav) == DVDNAV_STATUS_OK && vm->state.pgc == above, "go up leads to the other menu");
  check(nav.position_current.still == 0 && vm->hop_channel == 2, "and leaves the still frame");
  pthread_mutex_destroy(&nav.vm_lock);
}

int main(void) {
  vm_t vm;
  pgc_t pgc;
  cell_playback_t cells[4];
  pgc_program_map_t program_map[2] = { 1, 3 };
  vm_cmd_t cmd;

  memset(&vm, 0, sizeof(vm));
  memset(&pgc, 0, sizeof(pgc));
  memset(cells, 0, sizeof(cells));
  for(int i = 0; i < 4; i++) {
    cells[i].first_sector = 100 * (i + 1);
    cells[i].last_sector = 100 * (i + 1) + 99;
  }
  pgc.nr_of_cells = 4;
  pgc.nr_of_programs = 2;
  pgc.cell_playback = cells;
  pgc.program_map = program_map;

  vm.state.domain = DVD_DOMAIN_VMGM;
  vm.state.pgc = &pgc;
  vm.state.cellN = 1;
  vm.state.pgN = 1;

  cmd = link_cmd(0x01, 0x02);
  vm_exec_cmd(&vm, &cmd);
  check(vm.state.cellN == 2, "NextC moves to the next cell");
  check(vm.state.pgN == 1, "the second cell is still in the first program");

  vm_exec_cmd(&vm, &cmd);
  check(vm.state.cellN == 3 && vm.state.pgN == 2, "NextC into the second program updates the program");

  cmd = link_cmd(0x01, 0x03);
  vm_exec_cmd(&vm, &cmd);
  check(vm.state.cellN == 2 && vm.state.pgN == 1, "PrevC steps back a cell and a program");

  vm.state.cellN = 4;
  vm.state.pgN = 2;
  cmd = link_cmd(0x01, 0x05);
  vm_exec_cmd(&vm, &cmd);
  check(vm.state.cellN == 3 && vm.state.pgN == 2, "TopPG goes to the first cell of the program");

  cmd = link_cmd(0x01, 0x07);
  vm_exec_cmd(&vm, &cmd);
  check(vm.state.pgN == 1 && vm.state.cellN == 1, "PrevPG goes to the previous program");

  cmd = link_cmd(0x01, 0x06);
  vm_exec_cmd(&vm, &cmd);
  check(vm.state.pgN == 2 && vm.state.cellN == 3, "NextPG goes to the next program");

  memset(&cmd, 0, sizeof(cmd));
  cmd.bytes[0] = 0x75;                   /* gprm1 *= 0xffff */
  cmd.bytes[3] = 1;
  cmd.bytes[4] = 0xff;
  cmd.bytes[5] = 0xff;
  vm.state.registers.GPRM[1] = 0xffff;
  vm_exec_cmd(&vm, &cmd);
  check(vm.state.registers.GPRM[1] == 0xffff, "a product that is too large is limited");
  cmd.bytes[4] = 0;
  cmd.bytes[5] = 3;
  vm.state.registers.GPRM[1] = 5;
  vm_exec_cmd(&vm, &cmd);
  check(vm.state.registers.GPRM[1] == 15, "a small one is not");

  memset(&cmd, 0, sizeof(cmd));
  cmd.bytes[0] = 0x61;                   /* gprm1 = sprm31 */
  cmd.bytes[3] = 1;
  cmd.bytes[5] = 0x80 | 31;
  memset(vm.state.registers.GPRM, 0xff, sizeof(vm.state.registers.GPRM));
  vm_exec_cmd(&vm, &cmd);
  check(vm.state.registers.GPRM[1] == 0, "a system register that does not exist is 0");

  vm.state.registers.SPRM[8] = 0;
  cmd = link_cmd(0x01, 0x02);
  cmd.bytes[6] = 0x0c;
  vm_exec_cmd(&vm, &cmd);
  check(vm.state.registers.SPRM[8] == (3 << 10), "a link with a button selects that button");

  check_go_up(&vm, &pgc);

  return fails != 0;
}
