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

/* this test covers what the calls of the library answer on a DVD-Audio handle */
/* it builds its own disc tables and needs no disc */

#include <stdio.h>
#include <inttypes.h>
#include <string.h>

#include "dvdnav/dvdnav.h"
#include <dvdread/nav_types.h>

#include "vm/decoder.h"
#include "vm/vm.h"
#include "dvdnav_internal.h"
#include "audio/audio_nav.h"

#include "check.h"

int main(void) {
  dvdnav_t nav;
  audio_nav_t audio;
  static vm_t vm;
  const char *name = NULL;
  int32_t angle = 0, angles = 0;
  audio_attr_t attr;
  int32_t n = 7;
  uint32_t u = 7;
  uint64_t times[4];
  uint64_t duration = 0;
  uint64_t *ptimes = times;

  memset(&nav, 0, sizeof(nav));
  memset(&audio, 0, sizeof(audio));
  memset(&vm, 0, sizeof(vm));
  nav.audio = &audio;
  nav.vm = &vm;

  check(dvdnav_get_number_of_titles(&nav, &n) == DVDNAV_STATUS_OK && n == 0,
        "title count answers from the audio zone");
  check(dvdnav_get_number_of_parts(&nav, 1, &n) == DVDNAV_STATUS_ERR,
        "part count rejects a title this disc does not have");

  check(dvdnav_time_search(&nav, 0) == DVDNAV_STATUS_ERR,
        "time search needs a title that is playing");
  check(dvdnav_wait_skip(&nav) == DVDNAV_STATUS_ERR,
        "wait skip refuses an audio handle");
  audio.video_vm = 1;
  check(dvdnav_wait_skip(&nav) == DVDNAV_STATUS_OK,
        "wait skip is available while an AVTT runs on the video machine");
  {
    static pgc_t pgc;
    int32_t title = 0, part = 0;

    audio.title = 1;
    audio.program = 1;
    audio.video_started = 1;
    vm.state.pgc = &pgc;
    vm.state.pgN = 4;
    check(dvdnav_current_title_info(&nav, &title, &part) == DVDNAV_STATUS_OK &&
          title == 1 && part == 4,
          "a linked video title reads past the title list at its own chapter");
    vm.state.pgc = NULL;
    audio.video_started = 0;
    audio.title = 0;
    audio.program = 0;
  }
  audio.video_vm = 0;
  check(dvdnav_describe_title_chapters(&nav, 1, &ptimes, &duration) == 0 &&
        ptimes == NULL && duration == 0,
        "chapter description answers empty for a disc with no titles");

  /* the refusal sentinel does not fit the return type */
  /* so callers see 0xFF */
  check(dvdnav_get_video_aspect(&nav) == 0xff,
        "video aspect refuses an audio handle");
  (void) u;

  check(dvdnav_get_angle_info(&nav, &angle, &angles) == DVDNAV_STATUS_OK &&
        angle == 1 && angles == 1, "the audio zone has one angle");
  check(dvdnav_get_number_of_angles(&nav, 1, &angles) == DVDNAV_STATUS_ERR,
        "angle count rejects a title this disc does not have");
  check(dvdnav_get_title_string(&nav, &name) == DVDNAV_STATUS_OK && name && !*name,
        "the disc name answers empty when none was read");
  nav.started = 1;
  check(dvdnav_get_audio_attr(&nav, 0, &attr) == DVDNAV_STATUS_ERR &&
        dvdnav_get_active_audio_stream(&nav) == -1,
        "stream queries fail without a video program");
  check(dvdnav_go_up(&nav) == DVDNAV_STATUS_ERR,
        "go up fails without a video program");

  printf(fails ? "%d failure(s)\n" : "ok\n", fails);
  return fails != 0;
}
