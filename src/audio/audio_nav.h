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

#ifndef LIBDVDNAV_AUDIO_NAV_H
#define LIBDVDNAV_AUDIO_NAV_H

#include <dvdread/dvd_reader.h>
#include <dvdread/ifo_types.h>
#include <dvdread/nav_types.h>

#include "dvdnav/dvdnav.h"
#include "vm/decoder.h"
#include "vm/vm.h"

typedef struct dvdnav_s dvdnav_t;

typedef enum {
  AUDIO_ZONE_AUDIO_ONLY = 0,
  AUDIO_ZONE_HYBRID
} audio_zone_t;

typedef struct audio_nav_s {
  dvd_reader_t *dvd;            /* the audio zone */
  dvd_reader_t *video;          /* the video zone of a hybrid disc */
                                /* NULL for an audio-only disc */

  ifo_handle_t *amgi;           /* audio manager information from AUDIO_TS.IFO */

  audio_zone_t  zone;
  int           title_table;    /* 1 ATT 2 AOTT */

  dvdnav_dvda_source_t source; /* what the next block comes from */
  int           interactive;

  dvd_file_t   *menu;           /* AUDIO_TS.VOB while the album menu shows */
  int           page;           /* 1-based album menu page being read */
  int           cell;           /* 1-based cell of that page */
  uint32_t      block;          /* next sector of the cell, absolute in the VOB */
  uint32_t      cell_last;      /* last sector of the cell */
  int           still_seconds;  /* how long a still holds the page */
                                /* 0xFF waits for the listener to press a button */
  int           still_offered;
  int           button;
  int          *page_button;
  registers_t   registers;
  vm_t         *vm;
  int           taken;
  link_t        link;
  int           link_pending;
  int           spins;
  int           state_sent;
  int           hop_pending;
  int           palette_pending;
  int           hl_pending;

  uint8_t      *text;           /* the audio text data manager read from AUDIO_TS.IFO */
                                /* NULL when the disc has none or it was not read yet */
  uint32_t      text_size;      /* its length in bytes */
  int           text_tried;     /* one when the read was already attempted */

  char         *path;           /* the disc without the zone suffix */

  void                *priv;
  dvdnav_logger_cb     logcb;
} audio_nav_t;

/* finds one item text and gives it back as the bytes of the disc the caller frees */
/* charset_name is set to the iconv name of their encoding and is not freed */
/* level is 1 album and 2 group and 3 track and 4 index and 5 spotlight */
/* group is 1 to 9 and track counts from 1 inside the group */
/* sub counts the indexes or the spotlights from 1 inside the track */
/* item is the application code of the text entry like 0x30 for an album title */
char *audio_text_get(audio_nav_t *audio, const char *lang, int level, int aott,
                     int group, int track, int sub, int item, const char **charset_name);

/* frees the cached text data */
void audio_text_free(audio_nav_t *audio);

/* path is the disc without the zone suffix */
audio_nav_t *audio_nav_open(void *priv, const dvdnav_logger_cb *logcb,
                            const char *path);

int audio_nav_reset(audio_nav_t *audio);

/* the caller sets its own copy to NULL first */
/* or both free the same files */
audio_nav_t *audio_nav_dup(const audio_nav_t *src);

void audio_nav_close(audio_nav_t *audio);

/* one when the title list comes from the audio only table and not from the ATT table */
int audio_nav_titles_are_aott(const audio_nav_t *audio);
int audio_nav_start(audio_nav_t *audio);

dvd_file_t *audio_nav_source_file(const audio_nav_t *audio);

int audio_nav_title_count(const audio_nav_t *audio);

const track_info_t *audio_nav_title(const audio_nav_t *audio, int title);

int audio_nav_part_count(const audio_nav_t *audio, int title);

int audio_nav_title_is_audio(const track_info_t *row);

void audio_nav_describe(const audio_nav_t *audio,
                        dvdnav_dvda_source_event_t *state);

int audio_menu_page_count(const audio_nav_t *audio);
const pgc_t *audio_menu_page(const audio_nav_t *audio, int page);
int audio_menu_entry_page(const audio_nav_t *audio);

typedef enum {
  AUDIO_STEP_BLOCK = 0,
  AUDIO_STEP_AGAIN,     /* nothing yet ask again */
  AUDIO_STEP_STILL,
  AUDIO_STEP_STOP,
  AUDIO_STEP_ERROR
} audio_step_t;

audio_step_t audio_menu_step(audio_nav_t *audio, uint32_t *sector);

audio_step_t audio_menu_open_page(audio_nav_t *audio, int page);

void audio_menu_start_button(audio_nav_t *audio, const pci_t *pci);

int audio_menu_move_page(audio_nav_t *audio, int step);

void audio_menu_select(audio_nav_t *audio, int button);

int audio_menu_activate(audio_nav_t *audio, const pci_t *pci);

/* audio only opcodes rewritten into ones the video machine knows */
void audio_menu_translate(vm_cmd_t *dest, const vm_cmd_t *src, int nr);
int audio_menu_eval(audio_nav_t *audio, const vm_cmd_t *cmds, int nr,
                    link_t *link);

int audio_menu_accepts_buttons(const audio_nav_t *audio);

#endif /* LIBDVDNAV_AUDIO_NAV_H */
