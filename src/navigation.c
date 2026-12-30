/*
 * Copyright (C) 2000 Rich Wareham <richwareham@users.sourceforge.net>
 *
 * This file is part of libdvdnav, a DVD navigation library.
 *
 * libdvdnav is free software; you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation; either version 2 of the License, or
 * (at your option) any later version.
 *
 * libdvdnav is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License along
 * with libdvdnav; if not, see <https://www.gnu.org/licenses/>.
 */

#ifdef HAVE_CONFIG_H
#include "config.h"
#endif

#include "dvdnav/dvdnav.h"
#include <dvdread/nav_types.h>

#include <inttypes.h>
#include <limits.h>
#include <string.h>
#include <sys/time.h>
#include "vm/decoder.h"
#include "vm/vm.h"
#include "dvdnav_internal.h"
#include "audio/audio_nav.h"

/* Navigation API calls */

dvdnav_status_t dvdnav_still_skip(dvdnav_t *this) {
  if (dvdnav_audio_active(this)) {
    pthread_mutex_lock(&this->vm_lock);
    this->audio->still_seconds = 0;
    pthread_mutex_unlock(&this->vm_lock);
    return DVDNAV_STATUS_OK;
  }

  pthread_mutex_lock(&this->vm_lock);
  this->position_current.still = 0;
  pthread_mutex_unlock(&this->vm_lock);
  this->skip_still = 1;
  this->sync_wait = 0;
  this->sync_wait_skip = 1;

  return DVDNAV_STATUS_OK;
}

dvdnav_status_t dvdnav_wait_skip(dvdnav_t *this) {
  if (!DVDNAV_ANSWERS(this, WAIT_SKIP))
    return DVDNAV_STATUS_ERR;

  this->sync_wait = 0;
  this->sync_wait_skip = 1;

  return DVDNAV_STATUS_OK;
}

dvdnav_status_t dvdnav_get_number_of_titles(dvdnav_t *this, int32_t *titles) {
  if (this->audio) {
    pthread_mutex_lock(&this->vm_lock);
    (*titles) = audio_nav_title_count(this->audio);
    pthread_mutex_unlock(&this->vm_lock);
    return DVDNAV_STATUS_OK;
  }

  if (!this->vm->vmgi) {
    printerr("Bad VM state.");
    return DVDNAV_STATUS_ERR;
  }

  (*titles) = vm_get_vmgi(this->vm)->tt_srpt->nr_of_srpts;

  return DVDNAV_STATUS_OK;
}

static dvdnav_status_t get_title_by_number(dvdnav_t *this, int32_t title,
                                           const title_info_t **pp_title)
{
    int32_t titlescount;
    dvdnav_status_t status = dvdnav_get_number_of_titles(this, &titlescount);
    if(status == DVDNAV_STATUS_OK)
    {
        if ((title < 1) || (title > titlescount)) {
          printerr("Passed a title number out of range.");
          status = DVDNAV_STATUS_ERR;
        }
        else {
            *pp_title = &vm_get_vmgi(this->vm)->tt_srpt->title[title-1];
        }
    }
    return status;
}

dvdnav_status_t dvdnav_get_number_of_parts(dvdnav_t *this, int32_t title, int32_t *parts) {
  const title_info_t *info;

  if (this->audio) {
    int found;

    pthread_mutex_lock(&this->vm_lock);
    found = audio_nav_title(this->audio, title) != NULL;
    if (found)
      (*parts) = audio_nav_part_count(this->audio, title);
    pthread_mutex_unlock(&this->vm_lock);
    if (!found) {
      printerr("Passed a title number out of range.");
      return DVDNAV_STATUS_ERR;
    }
    return DVDNAV_STATUS_OK;
  }

  dvdnav_status_t status = get_title_by_number(this, title, &info);
  if(status == DVDNAV_STATUS_OK)
      (*parts) = info->nr_of_ptts;
  return status;
}

dvdnav_status_t dvdnav_get_number_of_angles(dvdnav_t *this, int32_t title, int32_t *angles) {
  if (!DVDNAV_ANSWERS(this, GET_NUMBER_OF_ANGLES))
    return DVDNAV_STATUS_ERR;
  if (dvdnav_audio_active(this)) {
    int found;

    pthread_mutex_lock(&this->vm_lock);
    found = audio_nav_title(this->audio, title) != NULL;
    pthread_mutex_unlock(&this->vm_lock);
    if (!found)
      return DVDNAV_STATUS_ERR;
    *angles = 1;
    return DVDNAV_STATUS_OK;
  }

    const title_info_t *info;
    dvdnav_status_t status = get_title_by_number(this, title, &info);
    if(status == DVDNAV_STATUS_OK)
        (*angles) = info->nr_of_angles;
    return status;
}

dvdnav_status_t dvdnav_current_title_info(dvdnav_t *this, int32_t *title, int32_t *part) {
  int32_t retval;

  pthread_mutex_lock(&this->vm_lock);
  if (this->audio) {
    if (this->audio->source == DVDNAV_DVDA_SOURCE_MENU
        && !this->audio->video_vm) {
      *title = 0;
      *part = DVD_MENU_Title;
    } else if (this->audio->video_started && this->vm && this->vm->state.pgc) {
      *title = audio_nav_title_count(this->audio) + 1;
      *part = this->vm->state.pgN;
    } else {
      *title = this->audio->title;
      *part = this->audio->program;
    }
    pthread_mutex_unlock(&this->vm_lock);
    return DVDNAV_STATUS_OK;
  }

  if (!this->vm->vtsi || !this->vm->vmgi) {
    printerr("Bad VM state.");
    pthread_mutex_unlock(&this->vm_lock);
    return DVDNAV_STATUS_ERR;
  }
  if (!this->started) {
    printerr("Virtual DVD machine not started.");
    pthread_mutex_unlock(&this->vm_lock);
    return DVDNAV_STATUS_ERR;
  }
  if (!this->vm->state.pgc) {
    printerr("No current PGC.");
    pthread_mutex_unlock(&this->vm_lock);
    return DVDNAV_STATUS_ERR;
  }
  if ( (this->vm->state.domain == DVD_DOMAIN_VTSMenu)
      || (this->vm->state.domain == DVD_DOMAIN_VMGM) ) {
    /* Get current Menu ID: into *part. */
    if(! vm_get_current_menu(this->vm, part)) {
      pthread_mutex_unlock(&this->vm_lock);
      return DVDNAV_STATUS_ERR;
    }
    if (*part > -1) {
      *title = 0;
      pthread_mutex_unlock(&this->vm_lock);
      return DVDNAV_STATUS_OK;
    }
  }
  if (this->vm->state.domain == DVD_DOMAIN_VTSTitle) {
    retval = vm_get_current_title_part(this->vm, title, part);
    pthread_mutex_unlock(&this->vm_lock);
    return retval ? DVDNAV_STATUS_OK : DVDNAV_STATUS_ERR;
  }
  printerr("Not in a title or menu.");
  pthread_mutex_unlock(&this->vm_lock);
  return DVDNAV_STATUS_ERR;
}

dvdnav_status_t dvdnav_current_title_program(dvdnav_t *this, int32_t *title, int32_t *pgcn, int32_t *pgn) {
  int32_t retval;
  int32_t part;

  pthread_mutex_lock(&this->vm_lock);
  if (this->audio) {
    if (this->audio->source == DVDNAV_DVDA_SOURCE_MENU) {
      *title = 0;
      *pgcn = this->audio->page;
      *pgn = 1;
    } else {
      *title = this->audio->title;
      *pgcn = this->audio->record;
      *pgn = this->audio->program;
    }
    pthread_mutex_unlock(&this->vm_lock);
    return DVDNAV_STATUS_OK;
  }

  if (!this->vm->vtsi || !this->vm->vmgi) {
    printerr("Bad VM state.");
    pthread_mutex_unlock(&this->vm_lock);
    return DVDNAV_STATUS_ERR;
  }
  if (!this->started) {
    printerr("Virtual DVD machine not started.");
    pthread_mutex_unlock(&this->vm_lock);
    return DVDNAV_STATUS_ERR;
  }
  if (!this->vm->state.pgc) {
    printerr("No current PGC.");
    pthread_mutex_unlock(&this->vm_lock);
    return DVDNAV_STATUS_ERR;
  }
  if ( (this->vm->state.domain == DVD_DOMAIN_VTSMenu)
      || (this->vm->state.domain == DVD_DOMAIN_VMGM) ) {
    /* Get current Menu ID: into *part. */
    if(! vm_get_current_menu(this->vm, &part)) {
      pthread_mutex_unlock(&this->vm_lock);
      return DVDNAV_STATUS_ERR;
    }
    if (part > -1) {
      *title = 0;
      *pgcn = this->vm->state.pgcN;
      *pgn = this->vm->state.pgN;
      pthread_mutex_unlock(&this->vm_lock);
      return DVDNAV_STATUS_OK;
    }
  }
  if (this->vm->state.domain == DVD_DOMAIN_VTSTitle) {
    retval = vm_get_current_title_part(this->vm, title, &part);
    *pgcn = this->vm->state.pgcN;
    *pgn = this->vm->state.pgN;
    pthread_mutex_unlock(&this->vm_lock);
    return retval ? DVDNAV_STATUS_OK : DVDNAV_STATUS_ERR;
  }
  printerr("Not in a title or menu.");
  pthread_mutex_unlock(&this->vm_lock);
  return DVDNAV_STATUS_ERR;
}

dvdnav_status_t dvdnav_title_play(dvdnav_t *this, int32_t title) {
  return dvdnav_part_play(this, title, 1);
}

/* a play operation of the user starts from cleared general parameters */
static void audio_play_begin(dvdnav_t *this) {
  if (dvdnav_audio_uses_video_vm(this))
    dvdnav_audio_video_leave(this, DVDNAV_VIDEO_CLOSE);
  memset(this->audio->registers.GPRM, 0, sizeof(this->audio->registers.GPRM));
}

/* ends a play call that holds the vm lock */
static dvdnav_status_t audio_play_end(dvdnav_t *this, audio_step_t step, const char *error) {
  dvdnav_status_t status = step == AUDIO_STEP_AGAIN ? DVDNAV_STATUS_OK : DVDNAV_STATUS_ERR;

  if (status == DVDNAV_STATUS_OK)
    this->started = 1;
  pthread_mutex_unlock(&this->vm_lock);
  if (status == DVDNAV_STATUS_ERR)
    printerr(error);
  return status;
}

dvdnav_status_t dvdnav_program_play(dvdnav_t *this, int32_t title, int32_t pgcn, int32_t pgn) {
  if (!DVDNAV_ANSWERS(this, PROGRAM_PLAY))
    return DVDNAV_STATUS_ERR;

  int32_t retval;

  pthread_mutex_lock(&this->vm_lock);
  if (!this->vm->vmgi) {
    printerr("Bad VM state.");
    pthread_mutex_unlock(&this->vm_lock);
    return DVDNAV_STATUS_ERR;
  }
  if (!this->started) {
    /* don't report an error but be nice */
    vm_start(this->vm);
    this->started = 1;
  }
  if (!this->vm->state.pgc) {
    printerr("No current PGC.");
    pthread_mutex_unlock(&this->vm_lock);
    return DVDNAV_STATUS_ERR;
  }
  if((title < 1) || (title > this->vm->vmgi->tt_srpt->nr_of_srpts)) {
    printerr("Title out of range.");
    pthread_mutex_unlock(&this->vm_lock);
    return DVDNAV_STATUS_ERR;
  }

  retval = vm_jump_title_program(this->vm, title, pgcn, pgn);
  if (retval) {
    this->cur_cell_time = 0;
    this->position_current.still = 0;
    this->vm->hop_channel++;
  }
  pthread_mutex_unlock(&this->vm_lock);

  return retval ? DVDNAV_STATUS_OK : DVDNAV_STATUS_ERR;
}

dvdnav_status_t dvdnav_part_play(dvdnav_t *this, int32_t title, int32_t part) {
  if (this->audio) {
    pthread_mutex_lock(&this->vm_lock);
    audio_play_begin(this);
    return audio_play_end(this, audio_title_play(this->audio, title, part),
                          "That title cannot be played from the audio zone.");
  }

  int32_t retval;

  pthread_mutex_lock(&this->vm_lock);
  if (!this->vm->vmgi) {
    printerr("Bad VM state.");
    pthread_mutex_unlock(&this->vm_lock);
    return DVDNAV_STATUS_ERR;
  }
  if (!this->started) {
    /* don't report an error but be nice */
    vm_start(this->vm);
    this->started = 1;
  }
  if (!this->vm->state.pgc) {
    printerr("No current PGC.");
    pthread_mutex_unlock(&this->vm_lock);
    return DVDNAV_STATUS_ERR;
  }
  if((title < 1) || (title > this->vm->vmgi->tt_srpt->nr_of_srpts)) {
    printerr("Title out of range.");
    pthread_mutex_unlock(&this->vm_lock);
    return DVDNAV_STATUS_ERR;
  }
  if((part < 1) || (part > this->vm->vmgi->tt_srpt->title[title-1].nr_of_ptts)) {
    printerr("Part out of range.");
    pthread_mutex_unlock(&this->vm_lock);
    return DVDNAV_STATUS_ERR;
  }

  retval = vm_jump_title_part(this->vm, title, part);
  if (retval) {
    this->cur_cell_time = 0;
    this->position_current.still = 0;
    this->vm->hop_channel++;
  }
  pthread_mutex_unlock(&this->vm_lock);

  return retval ? DVDNAV_STATUS_OK : DVDNAV_STATUS_ERR;
}

dvdnav_status_t dvdnav_part_play_auto_stop(dvdnav_t *this, int32_t title,
                                           int32_t part, int32_t parts_to_play) {
  /* FIXME: Implement auto-stop */
  (void)parts_to_play;

 if (dvdnav_part_play(this, title, part) == DVDNAV_STATUS_OK)
   printerr("Not implemented yet.");
 return DVDNAV_STATUS_ERR;
}

dvdnav_status_t dvdnav_time_play(dvdnav_t *this, int32_t title,
                                 uint64_t time) {
  /* FIXME: Implement */
  (void)title;
  (void)time;

  printerr("Not implemented yet.");
  return DVDNAV_STATUS_ERR;
}

dvdnav_status_t dvdnav_stop(dvdnav_t *this) {
  pthread_mutex_lock(&this->vm_lock);
  if (this->audio) {
    if (dvdnav_audio_uses_video_vm(this))
      dvdnav_audio_video_leave(this, DVDNAV_VIDEO_CLOSE);
    this->started = 0;
  } else
    this->vm->stopped = 1;
  pthread_mutex_unlock(&this->vm_lock);
  return DVDNAV_STATUS_OK;
}

dvdnav_status_t dvdnav_go_up(dvdnav_t *this) {
  if (!DVDNAV_ANSWERS(this, GO_UP))
    return DVDNAV_STATUS_ERR;
  if (dvdnav_audio_active(this)) {
    int ok;

    pthread_mutex_lock(&this->vm_lock);
    ok = audio_menu_go_up(this->audio);
    pthread_mutex_unlock(&this->vm_lock);
    return ok ? DVDNAV_STATUS_OK : DVDNAV_STATUS_ERR;
  }
  /* A nice easy function... delegate to the VM */
  int retval;
  pthread_mutex_lock(&this->vm_lock);
  if (!this->vm->state.pgc) {
    printerr("No current PGC.");
    pthread_mutex_unlock(&this->vm_lock);
    return DVDNAV_STATUS_ERR;
  }

  retval = vm_jump_up(this->vm);
  if (retval) {
    /* leave the still frame of the menu left behind, as a jump does */
    this->cur_cell_time = 0;
    this->position_current.still = 0;
    this->vm->hop_channel++;
  }
  pthread_mutex_unlock(&this->vm_lock);

  return retval ? DVDNAV_STATUS_OK : DVDNAV_STATUS_ERR;
}
