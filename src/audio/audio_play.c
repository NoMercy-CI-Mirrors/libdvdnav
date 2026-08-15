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

#include "config.h"

#include <dvdread/dvd_reader.h>
#include <dvdread/nav_read.h>
#include <dvdread/nav_types.h>
#include <string.h>

#include "dvdnav/dvdnav.h"
#include "vm/decoder.h"
#include "vm/vm.h"
#include "vm/getset.h"
#include "dvdnav_internal.h"
#include "audio_nav.h"
#include "logger.h"
#include "read_cache.h"

/* a still pack header is shorter so the packet is searched for */
/* the byte after the length is the substream id */
/* 0x00 is a menu and 0x02 is a still */
#define AUDIO_NAV_SEARCH_END 0x40
#define AUDIO_NAV_MENU       0x00
#define AUDIO_NAV_DSI        0x01
#define AUDIO_NAV_STILL      0x02

static uint8_t *audio_block_nav_pci(uint8_t *block, uint8_t substream) {
  static const uint8_t start[4] = { 0x00, 0x00, 0x01, 0xbf };

  for(int i = 0x0e; i < AUDIO_NAV_SEARCH_END; i++)
    if(memcmp(block + i, start, sizeof(start)) == 0 && block[i + 6] == substream)
      return block + i + 7;

  return NULL;
}

/* require PCI and DSI so a 00 00 01 bf in a video pack is not taken for a NAV */
static uint8_t *audio_block_title_pci(uint8_t *block) {
  static const uint8_t start[4] = { 0x00, 0x00, 0x01, 0xbf };
  uint8_t *pci = audio_block_nav_pci(block, AUDIO_NAV_MENU);

  if(!pci)
    return NULL;

  for(int i = 0x40; i < DVD_VIDEO_LB_LEN - 7; i++)
    if(memcmp(block + i, start, sizeof(start)) == 0 && block[i + 6] == AUDIO_NAV_DSI)
      return pci;

  return NULL;
}

int dvdnav_audio_video_left_title(const dvdnav_t *this)
{
  return !this->vm || this->vm->stopped || !this->vm->state.pgc
         || this->vm->state.domain != DVD_DOMAIN_VTSTitle
         || this->vm->state.vtsN != this->audio->vts
         || this->vm->state.TTN_REG != this->audio->video_ttn;
}

dvdnav_status_t dvdnav_audio_video_enter(dvdnav_t *this)
{
  audio_nav_t *audio = this->audio;
  int title;

  if(!audio->path) {
    printerr("This DVD-Audio session has no video zone.");
    return DVDNAV_STATUS_ERR;
  }

  if(!this->vm->dvd) {
    if(!vm_reset(this->vm, audio->path, NULL, NULL)) {
      printerr("Could not open the video zone.");
      return DVDNAV_STATUS_ERR;
    }
  }
  this->vm->stopped = 0;

  title = audio->video_ttn;
  if(!title && this->vm->vmgi)
    title = get_TT(this->vm, audio->vts, audio->vts_ttn);
  if(!title) {
    printerr("That video title is not in the video manager.");
    return DVDNAV_STATUS_ERR;
  }
  audio->video_ttn = title;

  if(!vm_jump_title_part(this->vm, title,
                         audio->video_part >= 1 ? audio->video_part : 1)) {
    printerr("Could not start that video title.");
    return DVDNAV_STATUS_ERR;
  }

  this->file = NULL;
  dvdnav_reset_state(this);
  this->position_current.button = -1;
  this->started = 1;
  audio->video_started = 1;
  this->vm->hop_channel++;
  return DVDNAV_STATUS_OK;
}

void dvdnav_audio_video_leave(dvdnav_t *this, int to_menu)
{
  audio_nav_t *audio;
  int started;

  if(!this || !this->audio)
    return;

  audio = this->audio;
  if(audio->video_started && this->file)
    DVDCloseFile(this->file);
  this->file = NULL;
  if(this->vm)
    vm_stop(this->vm);

  audio->video_vm = 0;
  audio->video_started = 0;
  audio->video_ttn = 0;
  started = this->started;
  dvdnav_reset_state(this);
  this->started = started;
  this->position_current.button = -1;

  if(to_menu && audio_menu_page_count(audio) > 0)
    audio_menu_open_page(audio, audio_menu_entry_page(audio));
  else
    audio_title_close(audio);
}

/* btnit holds 36 buttons and btn_ns comes straight off the disc */
static void audio_nav_clamp_buttons(pci_t *pci) {
  if(pci->hli.hl_gi.btn_ns > 36)
    pci->hli.hl_gi.btn_ns = 36;
  if(pci->hli.hl_gi.fosl_btnn > pci->hli.hl_gi.btn_ns)
    pci->hli.hl_gi.fosl_btnn = 0;
}

dvdnav_status_t dvdnav_audio_next_block(dvdnav_t *this, uint8_t **buf,
                                        int32_t *event, int32_t *len) {
  audio_nav_t *audio = this->audio;
  uint32_t sector = 0;

  (*event) = DVDNAV_NOP;
  (*len) = 0;

  if(!this->started) {
    if(!audio_nav_start(audio)) {
      printerr("Could not start the DVD-Audio disc.");
      return DVDNAV_STATUS_ERR;
    }
    this->file = audio_nav_source_file(audio);
    dvdnav_read_cache_clear(this->cache);
    this->started = 1;
  }

  for(;;) {
    if(this->file != audio_nav_source_file(audio)) {
      this->file = audio_nav_source_file(audio);
      dvdnav_read_cache_clear(this->cache);
    }

    if(!audio->state_sent) {
      dvdnav_dvda_source_event_t *state = (dvdnav_dvda_source_event_t *)*buf;

      audio_nav_describe(audio, state);
      audio->state_sent = 1;
      if(audio->source == DVDNAV_DVDA_SOURCE_STILL) {
        memset(&this->pci, 0, sizeof(this->pci));
        this->position_current.button = -1;
      }
      if(audio->source == DVDNAV_DVDA_SOURCE_AUDIO)
        audio->restart_time = 0;
      (*event) = DVDNAV_DVDA_SOURCE_CHANGE;
      (*len) = sizeof(*state);
      return DVDNAV_STATUS_OK;
    }

    /* the length has to go out before the still */
    /* or a seek over the picture scales against the last program */
    if(audio->source != DVDNAV_DVDA_SOURCE_MENU && !audio->cell_sent) {
      dvdnav_cell_change_event_t *cell = (dvdnav_cell_change_event_t *)*buf;

      memset(cell, 0, sizeof(*cell));
      audio->cell_sent = 1;
      cell->cellN = audio->cell;
      cell->pgN = audio->program;
      cell->pg_length = audio_title_program_pts(audio);
      cell->pgc_length = audio_title_length_pts(audio);
      if(!cell->pgc_length)
        cell->pgc_length = cell->pg_length;
      (*event) = DVDNAV_CELL_CHANGE;
      (*len) = sizeof(*cell);
      return DVDNAV_STATUS_OK;
    }

    if(audio->hop_pending) {
      audio->hop_pending = 0;
      (*event) = DVDNAV_HOP_CHANNEL;
      return DVDNAV_STATUS_OK;
    }

    if(audio->palette_pending) {
      audio->palette_pending = 0;
      if(audio_nav_palette(audio, (uint32_t *)*buf)) {
        (*event) = DVDNAV_SPU_CLUT_CHANGE;
        (*len) = AUDIO_PALETTE_SIZE * sizeof(uint32_t);
        return DVDNAV_STATUS_OK;
      }
    }

    if(audio->button > 0 && this->position_current.button != audio->button
       && this->pci.hli.hl_gi.hli_ss
       && audio->button <= this->pci.hli.hl_gi.btn_ns) {
      dvdnav_highlight_event_t *hevent = (dvdnav_highlight_event_t *)*buf;

      this->position_current.button = audio->button;
      hevent->display = 1;
      hevent->buttonN = (uint32_t)audio->button;
      (*event) = DVDNAV_HIGHLIGHT;
      (*len) = sizeof(*hevent);
      return DVDNAV_STATUS_OK;
    }

    switch(audio_nav_step(audio, &sector)) {
    case AUDIO_STEP_BLOCK:
      if(dvdnav_read_cache_block(this->cache, (int)sector, 1, buf) <= 0) {
        printerr("Error reading a block of the DVD-Audio disc.");
        return DVDNAV_STATUS_ERR;
      }
      (*len) = DVD_VIDEO_LB_LEN;
      (*event) = DVDNAV_BLOCK_OK;
      if(audio->source == DVDNAV_DVDA_SOURCE_AUDIO)
        audio_title_note_block(audio, *buf);
      if(audio->source == DVDNAV_DVDA_SOURCE_MENU) {
        uint8_t *pci = audio_block_title_pci(*buf);

        if(pci) {
          memset(&this->dsi, 0, sizeof(this->dsi));
          navRead_PCI(&this->pci, pci);
          audio_nav_clamp_buttons(&this->pci);
          audio_menu_start_button(audio, &this->pci);
          if(audio->hl_pending) {
            this->position_current.button = -1;
            audio->hl_pending = 0;
          }
          (*event) = DVDNAV_NAV_PACKET;
        }
      } else if(audio->source == DVDNAV_DVDA_SOURCE_STILL) {
        uint8_t *pci = audio_block_nav_pci(*buf, AUDIO_NAV_STILL);

        if(pci) {
          memset(&this->dsi, 0, sizeof(this->dsi));
          navRead_ASV_PCI(&this->pci, pci);
          audio_nav_clamp_buttons(&this->pci);
          audio_still_start_button(audio, &this->pci);
          /* 0 would read as no button and clear the overlay */
          this->position_current.button = -1;
          (*event) = DVDNAV_NAV_PACKET;
        }
      }
      return DVDNAV_STATUS_OK;

    case AUDIO_STEP_STILL: {
      dvdnav_still_event_t *still = (dvdnav_still_event_t *)*buf;

      still->length = (uint16_t)audio->still_seconds;
      (*event) = DVDNAV_STILL_FRAME;
      (*len) = sizeof(*still);
      return DVDNAV_STATUS_OK;
    }

    case AUDIO_STEP_AGAIN:
      break;

    case AUDIO_STEP_STOP:
      (*event) = DVDNAV_STOP;
      this->started = 0;
      return DVDNAV_STATUS_OK;

    case AUDIO_STEP_ERROR:
    default:
      printerr("The DVD-Audio disc does not lead anywhere from here.");
      return DVDNAV_STATUS_ERR;
    }
  }
}

dvdnav_status_t dvdnav_audio_video_back_unlock(dvdnav_t *this, uint8_t **buf,
                                               int32_t *event, int32_t *len)
{
  dvdnav_status_t status;

  dvdnav_audio_video_leave(this, DVDNAV_VIDEO_TO_MENU);
  status = dvdnav_audio_next_block(this, buf, event, len);
  pthread_mutex_unlock(&this->vm_lock);
  return status;
}
