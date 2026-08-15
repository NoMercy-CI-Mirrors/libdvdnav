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

/* a nav pack carries the PCI in a private stream 2 packet of 0x3D4 bytes
 * at a fixed place in the sector
 * the substream id sits in the byte before the data navRead_PCI reads */
static int audio_block_is_nav(const uint8_t *block) {
  static const uint8_t header[7] = { 0x00, 0x00, 0x01, 0xbf, 0x03, 0xd4, 0x00 };

  return memcmp(block + 0x26, header, sizeof(header)) == 0;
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
      (*event) = DVDNAV_DVDA_SOURCE_CHANGE;
      (*len) = sizeof(*state);
      return DVDNAV_STATUS_OK;
    }

    if(audio->source == DVDNAV_DVDA_SOURCE_AUDIO && !audio->cell_sent) {
      dvdnav_cell_change_event_t *cell = (dvdnav_cell_change_event_t *)*buf;

      memset(cell, 0, sizeof(*cell));
      audio->cell_sent = 1;
      cell->cellN = audio->cell;
      cell->pgN = audio->program;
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
      const pgc_t *pgc = audio_menu_page(audio, audio->page);

      audio->palette_pending = 0;
      if(pgc) {
        (*event) = DVDNAV_SPU_CLUT_CHANGE;
        (*len) = sizeof(pgc->palette);
        memcpy(*buf, pgc->palette, sizeof(pgc->palette));
        return DVDNAV_STATUS_OK;
      }
    }

    if(audio->button > 0 && this->position_current.button != audio->button) {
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
      if(audio->source != DVDNAV_DVDA_SOURCE_AUDIO && audio_block_is_nav(*buf)) {
        navRead_PCI(&this->pci, *buf + 0x2d);
        audio_nav_clamp_buttons(&this->pci);
        audio_menu_start_button(audio, &this->pci);
        if(audio->hl_pending) {
          this->position_current.button = -1;
          audio->hl_pending = 0;
        }
        (*event) = DVDNAV_NAV_PACKET;
      } else {
        (*event) = DVDNAV_BLOCK_OK;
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
