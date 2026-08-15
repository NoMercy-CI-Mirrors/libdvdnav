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

  int           title_table;    /* which title table is used */
                                /* 1 is the audio title table ATT and 2 is the audio only one AOTT */

  dvdnav_dvda_source_t source;
  int           interactive;

  dvd_file_t   *menu;           /* the album menu objects from AUDIO_TS.VOB */
  int           page;

  dvd_file_t   *aob;
  ifo_handle_t *atsi;
  int           ats;
  int           title;
  int           record;
  int           program;
  int           program_last;
  int           restart_time;
  int           pts_valid;      /* one when pts_real was read from the last audio block */
  uint32_t      pts_real;       /* time into the program from the audio block timestamps in 90 kHz ticks */
  int           cell_sent;

  int           vts;
  int           vts_ttn;
  int           video_vm;
  int           video_started;
  int           video_ttn;
  int           video_part;

  dvd_file_t   *stills;         /* the still pictures from AUDIO_SV.VOB */
  int           still_first;
  int           still_count;
  int           still_index;
  int           still_effect[4]; /* start mode and start period and end mode and end period of the current still */
  int           still_frame_ticks; /* 90 kHz ticks of one video frame for the still's TV system */
  int           still_browsed;
  int           still_order;    /* display order mode of the program's stills */
                                /* 0 is sequential and 2 is random and 3 is shuffle */
  int           still_slot;     /* how many pictures were picked in random or shuffle order */
  int64_t       still_since;    /* program time in 90 kHz ticks when the current still appeared */
  int64_t       still_hold;     /* how long a browsable still stays in 90 kHz ticks */
                                /* 0 means until the listener moves on */
  uint8_t       still_perm[100]; /* the shuffle order of the stills in the unit */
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
  int           link_still;    /* the queued link counts stills and not programs */
  int           link_dlist;    /* a still to move to once the queued link runs */
                                /* 0 is none and +1 is the next still and -1 is the previous still */
                                /* 2 is the first still */
  int           spins;
  int           state_sent;
  int           hop_pending;
  int           palette_pending;
  int           hl_pending;

  int           resume_valid;   /* one when a menu call left a track to return to */
  int           resume_title;   /* the title that was playing */
  int           resume_program; /* its program */
  int           resume_button;  /* and the button that was selected */

  uint8_t      *text;           /* the audio text data manager read from AUDIO_TS.IFO */
                                /* NULL when the disc has none or it was not read yet */
  uint32_t      text_size;      /* its length in bytes */
  int           text_tried;     /* one when the read was already attempted */

  int           chapters_title;  /* the title whose chapter times are cached */
  uint32_t      chapters_n;      /* how many chapters that title has */
  uint64_t      chapters_duration; /* its length in 90 kHz ticks */
  uint64_t     *chapters_times;  /* the end of each chapter in 90 kHz ticks */
                                 /* kept so listing the titles does not read the disc every time */
  struct audio_simple_s *simple; /* a title record built from the simple audio manager */
                                /* NULL while the real title set is in use */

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

/* reads the timestamp of an audio block so the program time follows the stream */
/* a block without a timestamp leaves the time as it was */
void audio_title_note_block(audio_nav_t *audio, const uint8_t *block);

/* finds one item text and gives it back as the bytes of the disc the caller frees */
/* charset_name is set to the iconv name of their encoding and is not freed */
/* level is 1 album and 2 group and 3 track and 4 index and 5 spotlight */
/* group is 1 to 9 and track counts from 1 inside the group */
/* sub counts the indexes or the spotlights from 1 inside the track */
/* item is the application code of the text entry like 0x30 for an album title */
/* item 0 gives the first text of the entry whatever its code */
/* the album entry is the first one of the text data in the order the disc stores it */
/* real discs write a wrong start pointer for it so the pointer is not used */
char *audio_text_get(audio_nav_t *audio, const char *lang, int level, int aott,
                     int group, int track, int sub, int item, const char **charset_name);

/* frees the cached text data */
void audio_text_free(audio_nav_t *audio);

/* frees the cached chapter times */
void audio_title_chapters_free(audio_nav_t *audio);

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

/* the group number is the low nibble of the category byte */
/* the ATS number is another field and the two differ on some discs */
int audio_nav_title_group(const track_info_t *row);

/* the return to menu bit of a title */
int audio_nav_title_returns_to_menu(const track_info_t *row);

/* the track number counts the programs of a group from its first title on */
int audio_nav_group_track(const audio_nav_t *audio, int title, int program);

/* the title and program that a track number of the group of a title names */
int audio_nav_locate_track(const audio_nav_t *audio, int title, int track,
                           int *to_title, int *to_program);

/* the title after this one when it belongs to the same group or 0 */
int audio_nav_next_in_group(const audio_nav_t *audio, int title);

/* a menu call leaves the track to come back to */
void audio_nav_resume_store(audio_nav_t *audio);
int audio_nav_resume(audio_nav_t *audio);

int audio_nav_disc_title(const audio_nav_t *audio, int number, int part);

/* part is a track number counted over the group and program gets the one inside the title */
const track_info_t *audio_nav_call_title(const audio_nav_t *audio,
                                         int number, int part, int *program);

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

audio_step_t audio_title_call(audio_nav_t *audio, int number, int part);

uint32_t audio_title_program_pts(const audio_nav_t *audio);
uint32_t audio_title_length_pts(const audio_nav_t *audio);
int64_t audio_title_current_pts(const audio_nav_t *audio);
int64_t audio_title_elapsed_pts(const audio_nav_t *audio);
int audio_title_move_cell(audio_nav_t *audio, int step);
/* pos and len and seek's offset are title PTS matching the chapter times */
int audio_title_position(const audio_nav_t *audio, uint32_t *pos, uint32_t *len);
int audio_title_seek(audio_nav_t *audio, uint32_t offset);
uint32_t audio_title_chapter_times(const atsi_title_record_t *record,
                                   uint64_t **times, uint64_t *duration);
uint32_t audio_nav_describe_title(audio_nav_t *audio, int title,
                                  uint64_t **times, uint64_t *duration);

audio_step_t audio_title_step(audio_nav_t *audio, uint32_t *sector);

audio_step_t audio_still_step(audio_nav_t *audio, uint32_t *sector);

void audio_still_start_button(audio_nav_t *audio, const pci_t *pci);

int audio_still_move(audio_nav_t *audio, int step);

int audio_still_link_move(audio_nav_t *audio, int step);

int audio_still_due(audio_nav_t *audio);

int audio_still_show(audio_nav_t *audio, int number);

void audio_title_close(audio_nav_t *audio);

int audio_menu_move_page(audio_nav_t *audio, int step);
int audio_menu_go_up(audio_nav_t *audio);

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
