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

#ifdef HAVE_CONFIG_H
#include "config.h"
#endif

#include <stdarg.h>
#include <stdlib.h>
#include <string.h>

#include <dvdread/dvd_reader.h>
#include <dvdread/ifo_read.h>
#include <dvdread/ifo_types.h>

#include "audio_nav.h"

static void audio_nav_log(void *priv, dvd_logger_level_t level,
                          const char *fmt, va_list list) {
  audio_nav_t *audio = priv;

  if(audio->logcb.pf_log)
    audio->logcb.pf_log(audio->priv, (dvdnav_logger_level_t)level, fmt, list);
}

static int audio_nav_probe_hybrid(dvd_reader_t *video) {
  ifo_handle_t *vmgi;
  int hybrid;

  if(!video)
    return 0;

  vmgi = ifoOpen(video, 0);
  if(!vmgi)
    return 0;

  /* vmgi_mat is the same field as samg_mat on an audio handle */
  /* so the format is checked first */
  hybrid = vmgi->ifo_format == IFO_VIDEO
           && vmgi->vmgi_mat
           && vmgi->vmgi_mat->vmg_nr_of_title_sets > 0;

  ifoClose(vmgi);
  return hybrid;
}

static int audio_nav_load(audio_nav_t *audio) {
  dvd_logger_cb bridge = { .pf_log = audio_nav_log };
  const dvd_logger_cb *logcb = audio->logcb.pf_log ? &bridge : NULL;

  audio->dvd = DVDOpenAudio(audio, logcb, audio->path);
  if(!audio->dvd)
    return 0;

  audio->amgi = ifoOpen(audio->dvd, 0);
  if(!audio->amgi || audio->amgi->ifo_format != IFO_AUDIO)
    return 0;

  audio->video = DVDOpen2(audio, logcb, audio->path);
  if(audio_nav_probe_hybrid(audio->video)) {
    audio->zone = AUDIO_ZONE_HYBRID;
    audio->title_table = 1;
  } else {
    DVDClose(audio->video);
    audio->video = NULL;
  }

  if(audio->zone != AUDIO_ZONE_HYBRID) {
    audio->zone = AUDIO_ZONE_AUDIO_ONLY;
    audio->title_table = 2;
  }

  if(audio_menu_page_count(audio) > 0) {
    audio->page_button = calloc((size_t)audio_menu_page_count(audio),
                                sizeof(*audio->page_button));
    if(!audio->page_button)
      return 0;
  }

  audio->source = DVDNAV_DVDA_SOURCE_MENU;
  audio->interactive = 1;
  return 1;
}

int audio_nav_start(audio_nav_t *audio) {
  if(!audio)
    return 0;

  audio->interactive = 1;
  audio->state_sent = 0;
  audio->link_pending = 0;
  audio->spins = 0;
  memset(&audio->registers, 0, sizeof(audio->registers));

  if(!audio_nav_starts_on_menu(audio))
    return audio_title_play(audio, 1, 1) != AUDIO_STEP_ERROR;

  if(!audio->menu) {
    audio->menu = DVDOpenFile(audio->dvd, 0, DVD_READ_MENU_VOBS);
    if(!audio->menu)
      return 0;
  }

  audio->source = DVDNAV_DVDA_SOURCE_MENU;
  if(audio_menu_open_page(audio, audio_menu_entry_page(audio))
     == AUDIO_STEP_ERROR)
    return 0;
  return 1;
}

dvd_file_t *audio_nav_source_file(const audio_nav_t *audio) {
  if(!audio)
    return NULL;

  return audio->source == DVDNAV_DVDA_SOURCE_AUDIO ? audio->aob : audio->menu;
}

audio_step_t audio_nav_step(audio_nav_t *audio, uint32_t *sector) {
  if(!audio)
    return AUDIO_STEP_ERROR;

  if(audio->source == DVDNAV_DVDA_SOURCE_AUDIO && !audio->link_pending)
    return audio_title_step(audio, sector);

  return audio_menu_step(audio, sector);
}

void audio_nav_describe(const audio_nav_t *audio,
                        dvdnav_dvda_source_event_t *state) {
  memset(state, 0, sizeof(*state));
  state->source = audio->source;
  if(audio->interactive)
    state->flags |= DVDNAV_DVDA_INTERACTIVE;
  state->flags |= DVDNAV_DVDA_RESET_PTS;
}

static void audio_nav_unload(audio_nav_t *audio) {
  if(audio->vm) {
    audio->vm->vmgi = NULL;
    vm_free_vm(audio->vm);
    audio->vm = NULL;
  }
  audio_text_free(audio);
  audio_title_close(audio);

  free(audio->page_button);
  audio->page_button = NULL;

  if(audio->menu) {
    DVDCloseFile(audio->menu);
    audio->menu = NULL;
  }

  if(audio->amgi) {
    ifoClose(audio->amgi);
    audio->amgi = NULL;
  }
  if(audio->video) {
    DVDClose(audio->video);
    audio->video = NULL;
  }
  if(audio->dvd) {
    DVDClose(audio->dvd);
    audio->dvd = NULL;
  }
}

audio_nav_t *audio_nav_open(void *priv, const dvdnav_logger_cb *logcb,
                            const char *path) {
  audio_nav_t *audio;

  audio = calloc(1, sizeof(*audio));
  if(!audio)
    return NULL;

  audio->path = strdup(path);
  if(!audio->path) {
    free(audio);
    return NULL;
  }

  audio->priv = priv;
  if(logcb)
    audio->logcb = *logcb;

  if(!audio_nav_load(audio)) {
    audio_nav_close(audio);
    return NULL;
  }

  return audio;
}

int audio_nav_reset(audio_nav_t *audio) {
  if(!audio || !audio->path)
    return 0;

  audio_nav_unload(audio);
  audio->zone = AUDIO_ZONE_AUDIO_ONLY;
  return audio_nav_load(audio);
}

audio_nav_t *audio_nav_dup(const audio_nav_t *src) {
  if(!src || !src->path)
    return NULL;

  return audio_nav_open(src->priv, src->logcb.pf_log ? &src->logcb : NULL,
                        src->path);
}

void audio_nav_close(audio_nav_t *audio) {
  if(!audio)
    return;

  audio_nav_unload(audio);
  free(audio->path);
  free(audio);
}

static const tracks_info_table_t *audio_nav_public_title_table(const audio_nav_t *audio) {
  if(!audio || !audio->amgi)
    return NULL;

  return audio->title_table == 1 ? audio->amgi->info_table_first_sector
                                 : audio->amgi->info_table_second_sector;
}

int audio_nav_titles_are_aott(const audio_nav_t *audio) {
  return audio && audio->amgi
         && audio_nav_public_title_table(audio) == audio->amgi->info_table_second_sector;
}

int audio_nav_title_is_audio(const track_info_t *row) {
  return row && (row->type_and_rank & 0x80) != 0;
}

int audio_nav_title_count(const audio_nav_t *audio) {
  const tracks_info_table_t *table = audio_nav_public_title_table(audio);
  int count = 0;

  if(!table || !table->tracks_info)
    return 0;

  for(int i = 0; i < table->nr_of_titles; i++)
    if(table->tracks_info[i].type_and_rank != 0)
      count++;

  return count;
}

const track_info_t *audio_nav_title(const audio_nav_t *audio, int title) {
  const tracks_info_table_t *table = audio_nav_public_title_table(audio);
  int seen = 0;

  if(!table || !table->tracks_info || title < 1)
    return NULL;

  for(int i = 0; i < table->nr_of_titles; i++) {
    if(table->tracks_info[i].type_and_rank == 0)
      continue;
    if(++seen == title)
      return &table->tracks_info[i];
  }

  return NULL;
}

int audio_nav_part_count(const audio_nav_t *audio, int title) {
  const track_info_t *row = audio_nav_title(audio, title);

  if(!row)
    return 0;

  return row->nr_chapters_in_title;
}

int audio_nav_starts_on_menu(const audio_nav_t *audio) {
  if(!audio || !audio->amgi || !audio->amgi->amgi_mat)
    return 0;

  return audio->amgi->amgi_mat->autoplay == 0
         && audio->amgi->amgi_mat->amgm_pgci_ut_sa != 0;
}
