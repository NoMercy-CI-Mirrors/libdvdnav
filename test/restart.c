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
 * along with libdvdnav; if not, see <https://www.gnu.org/licenses/>.
 */

/* Playback starts over after a stop or a reset, for streams as well */

#include <pthread.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <dvdread/ifo_types.h>
#include <dvdread/nav_types.h>

#include "dvdnav/dvdnav.h"
#include "vm/decoder.h"
#include "vm/vm.h"
#include "dvdnav_internal.h"
#include "read_cache.h"

#include "check.h"

static int seeks, reads;

static int stream_seek(void *priv, uint64_t pos) {
  (void)priv;
  (void)pos;
  seeks++;
  return 0;
}

static int stream_read(void *priv, void *buffer, int size) {
  (void)priv;
  memset(buffer, 0, size);
  reads++;
  return size;
}

int main(void) {
  static cell_playback_t cell = { .last_sector = 9 };
  static pgc_program_map_t program_map[1] = { 1 };
  static pgc_t pgc = {
    .nr_of_programs = 1, .nr_of_cells = 1, .program_map = program_map, .cell_playback = &cell
  };
  static pgci_srp_t srp = { .entry_id = 0x82, .pgc = &pgc };
  static pgcit_t pgcit = { .nr_of_pgci_srp = 1, .pgci_srp = &srp };
  static pgci_lu_t lu = { .lang_code = ('e' << 8) | 'n', .pgcit = &pgcit };
  static pgci_ut_t pgci_ut = { .nr_of_lus = 1, .lu = &lu };
  static vmgi_mat_t vmgi_mat;
  static tt_srpt_t tt_srpt;
  static ifo_handle_t vmgi = {
    .ifo_format = IFO_VIDEO, .vmgi_mat = &vmgi_mat, .first_play_pgc = &pgc,
    .pgci_ut = &pgci_ut, .tt_srpt = &tt_srpt
  };
  static vm_t vm;
  dvdnav_t *nav = calloc(1, sizeof(*nav));
  dvdnav_stream_cb stream = { stream_seek, stream_read, NULL };
  uint8_t block[DVD_VIDEO_LB_LEN];
  int32_t event = -1, len = -1;
  dvdnav_t *dup = NULL;

  if(!nav)
    return 1;

  /* a handle opened with dvdnav_open_stream(): no path, but callbacks */
  pthread_mutex_init(&nav->vm_lock, NULL);
  nav->vm = &vm;
  nav->cache = dvdnav_read_cache_new(nav);
  vm.vmgi = &vmgi;
  vm.dvd = (dvd_reader_t *)&vm; /* only its presence matters */
  check(vm_reset(&vm, NULL, NULL, &stream) && vm.dvdstreamcb.pf_seek && vm.dvdstreamcb.pf_read,
        "the callbacks of a stream are set");

  check(dvdnav_reset(nav) == DVDNAV_STATUS_OK, "a stream can be reset");
  check(vm.dvdstreamcb.pf_seek && vm.dvdstreamcb.pf_read &&
        vm.dvdstreamcb.pf_seek(&vm, 0) == 0 && vm.dvdstreamcb.pf_read(&vm, block, 1) == 1 &&
        seeks == 1 && reads == 1, "and is still read through its callbacks");

  /* played up to the end of the first cell and stopped there */
  check(vm_start(&vm), "the VM starts");
  vm_position_get(&vm, &nav->position_current);
  nav->started = 1;
  nav->vobu.vobu_next = SRI_END_OF_CELL;
  check(dvdnav_stop(nav) == DVDNAV_STATUS_OK &&
        dvdnav_get_next_block(nav, block, &event, &len) == DVDNAV_STATUS_OK && event == DVDNAV_STOP,
        "stopping gives a stop event");
  check(dvdnav_get_next_block(nav, block, &event, &len) == DVDNAV_STATUS_OK && event == DVDNAV_HIGHLIGHT,
        "the first cell is played again after a stop");

  vm.state.domain = DVD_DOMAIN_VMGM;
  check(dvdnav_dup(&dup, nav) == DVDNAV_STATUS_OK && dup && !dup->path, "a stream can be duplicated");
  if(dup)
    dvdnav_free_dup(dup);

  pthread_mutex_destroy(&nav->vm_lock);
  if(nav->cache)
    dvdnav_read_cache_free(nav->cache); /* this frees nav too */
  else
    free(nav);
  return fails != 0;
}
