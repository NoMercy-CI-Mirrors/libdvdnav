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

/* a title set made up from the simple audio manager chapters of one group */
/* it stands in for the title set information when that cannot be read */
typedef struct audio_simple_s {
  ifo_handle_t           handle;
  atsi_mat_t             mat;
  atsi_title_table_t     table;
  atsi_title_index_t     index;
  atsi_title_record_t    record;
  atsi_track_timestamp_t *programs;
  atsi_track_pointer_t   *cells;
} audio_simple_t;

typedef enum {
  AUDIO_ZONE_AUDIO_ONLY = 0,
  AUDIO_ZONE_HYBRID
} audio_zone_t;

typedef enum {
  AUDIO_STEP_BLOCK = 0,
  AUDIO_STEP_AGAIN,     /* nothing to read yet so ask again */
  AUDIO_STEP_STILL,
  AUDIO_STEP_STOP,
  AUDIO_STEP_ERROR
} audio_step_t;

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

  dvd_file_t   *aob;            /* audio objects of the title being played */
  ifo_handle_t *atsi;           /* the audio title set they belong to */
  int           ats;            /* its 1-based number */
  int           title;          /* public title number being played */
  int           record;         /* 1-based entry of the title in that set */
  int           program;        /* 1-based program being played */
  int           program_last;   /* last pointer record of that program */
  int           restart_time;   /* the program starts a new timeline */
  int           cell_sent;

  dvd_file_t   *stills;         /* AUDIO_SV.VOB, shown while the music plays */
  int           still_first;    /* first display list record of the program */
  int           still_count;    /* how many stills the program has */
  int           still_index;    /* which of them is on screen */
  int           still_effect[4]; /* start mode and start period and end mode and end period of the current still */
  int           still_frame_ticks; /* 90 kHz ticks of one video frame for the still's TV system */
  int           still_browsed;  /* the listener steps through them */
  uint32_t      still_block;
  uint32_t      still_last;
  int           still_spu_count;

  int           cell;
  uint32_t      block;
  uint32_t      cell_last;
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
  int           link_still;    /* the queued link counts stills not programs */
  int           spins;
  int           state_sent;
  int           hop_pending;
  int           palette_pending;
  int           hl_pending;
  struct audio_simple_s *simple; /* a title record built from the simple audio manager */
                                /* NULL while the real title set is in use */

  int           resume_valid;   /* one when a menu call left a track to return to */
  int           resume_title;   /* the title that was playing */
  int           resume_program; /* its program */
  int           resume_button;  /* and the button that was selected */

  uint8_t      *text;           /* the audio text data manager read from AUDIO_TS.IFO */
                                /* NULL when the disc has none or it was not read yet */
  uint32_t      text_size;      /* its length in bytes */
  int           text_tried;     /* one when the read was already attempted */

  char         *path;           /* the disc without the zone suffix */

  void                *priv;
  dvdnav_logger_cb     logcb;
} audio_nav_t;

/* builds a stand-in title set from the chapters of one group of the simple audio manager */
/* skip chapters of the group are left out first and count chapters are taken after them */
/* a count of 0 takes every chapter that is left */
/* NULL when the disc has no such table or no chapter is left */
audio_simple_t *audio_simple_build(const samg_mat_t *samg, int group, int title,
                                   int skip, int count);
void audio_simple_free(audio_simple_t *simple);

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

int audio_nav_move(audio_nav_t *audio, int step);

audio_step_t audio_nav_step(audio_nav_t *audio, uint32_t *sector);

int audio_nav_title_count(const audio_nav_t *audio);

const track_info_t *audio_nav_title(const audio_nav_t *audio, int title);

int audio_nav_part_count(const audio_nav_t *audio, int title);

int audio_nav_title_is_audio(const track_info_t *row);
int audio_nav_starts_on_menu(const audio_nav_t *audio);

void audio_nav_describe(const audio_nav_t *audio,
                        dvdnav_dvda_source_event_t *state);

int audio_menu_page_count(const audio_nav_t *audio);
const pgc_t *audio_menu_page(const audio_nav_t *audio, int page);
int audio_menu_entry_page(const audio_nav_t *audio);

audio_step_t audio_menu_step(audio_nav_t *audio, uint32_t *sector);

audio_step_t audio_menu_open_page(audio_nav_t *audio, int page);

void audio_menu_start_button(audio_nav_t *audio, const pci_t *pci);

const atsi_title_record_t *audio_title_record(const audio_nav_t *audio);
audio_step_t audio_title_play(audio_nav_t *audio, int title, int part);

audio_step_t audio_title_step(audio_nav_t *audio, uint32_t *sector);

audio_step_t audio_still_step(audio_nav_t *audio, uint32_t *sector);

void audio_still_start_button(audio_nav_t *audio, const pci_t *pci);

int audio_still_move(audio_nav_t *audio, int step);

int audio_still_show(audio_nav_t *audio, int number);

void audio_title_close(audio_nav_t *audio);

int audio_menu_move_page(audio_nav_t *audio, int step);

void audio_menu_select(audio_nav_t *audio, int button);

int audio_menu_activate(audio_nav_t *audio, const pci_t *pci);

/* audio only opcodes rewritten into ones the video machine knows */
void audio_menu_translate(vm_cmd_t *dest, const vm_cmd_t *src, int nr);
int audio_menu_eval(audio_nav_t *audio, const vm_cmd_t *cmds, int nr,
                    link_t *link);

int audio_menu_accepts_buttons(const audio_nav_t *audio);

#define AUDIO_PALETTE_SIZE 16

/* a still is coloured by the ASVS palette not the menu page one */
int audio_nav_palette(const audio_nav_t *audio, uint32_t *dest);

/* the stream the disc asked for with 0x80 set when it is to stay hidden */
int audio_nav_spu_stream(const audio_nav_t *audio);

#endif /* LIBDVDNAV_AUDIO_NAV_H */
