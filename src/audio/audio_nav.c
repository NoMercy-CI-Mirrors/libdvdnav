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

#define TRACK_NUMBER_MASK 0x0f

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
  if(!audio_nav_probe_hybrid(audio->video)) {
    DVDClose(audio->video);
    audio->video = NULL;
  }

  audio->title_table = 2;

  if(audio_menu_page_count(audio) > 0) {
    audio->page_button = calloc((size_t)audio_menu_page_count(audio),
                                sizeof(*audio->page_button));
    if(!audio->page_button)
      return 0;
  }

  audio->menu = DVDOpenFile(audio->dvd, 0, DVD_READ_MENU_VOBS);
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

  if(!audio->menu)
    return 0;

  audio->source = DVDNAV_DVDA_SOURCE_MENU;
  if(audio_menu_open_page(audio, audio_menu_entry_page(audio))
     == AUDIO_STEP_ERROR)
    return 0;
  return 1;
}

dvd_file_t *audio_nav_source_file(const audio_nav_t *audio) {
  if(!audio)
    return NULL;

  switch(audio->source) {
  case DVDNAV_DVDA_SOURCE_AUDIO:  return audio->aob;
  case DVDNAV_DVDA_SOURCE_STILL: return audio->stills;
  case DVDNAV_DVDA_SOURCE_VIDEO:  return audio->aob;
  default:                       return audio->menu;
  }
}

audio_step_t audio_nav_step(audio_nav_t *audio, uint32_t *sector) {
  audio_step_t step;

  if(!audio)
    return AUDIO_STEP_ERROR;

  if(audio->video_vm)
    return AUDIO_STEP_AGAIN;

  if(audio->link_pending)
    step = audio_menu_step(audio, sector);
  else switch(audio->source) {
  case DVDNAV_DVDA_SOURCE_AUDIO:  step = audio_title_step(audio, sector); break;
  case DVDNAV_DVDA_SOURCE_STILL: step = audio_still_step(audio, sector); break;
  case DVDNAV_DVDA_SOURCE_VIDEO:  step = audio_title_step(audio, sector); break;
  default:                       step = audio_menu_step(audio, sector); break;
  }

  if(step == AUDIO_STEP_BLOCK)
    audio->spins = 0;

  return step;
}

int audio_nav_move(audio_nav_t *audio, int step) {
  if(!audio)
    return 0;

  if(audio->source == DVDNAV_DVDA_SOURCE_MENU)
    return audio_menu_move_page(audio, step);

  if(audio->still_browsed && (audio->still_count > 1 || audio->still_order))
    return audio_still_move(audio, step);

  if(audio->title < 1)
    return 0;

  if(step) {
    int track = audio_nav_group_track(audio, audio->title, audio->program) + step;
    int title, program;

    if(!audio_nav_locate_track(audio, audio->title, track, &title, &program))
      return 0;
    return audio_title_play(audio, title, program) == AUDIO_STEP_AGAIN;
  }

  return audio_title_play(audio, audio->title,
                          audio->program >= 1 ? audio->program : 1) == AUDIO_STEP_AGAIN;
}

/* SPRM 2 is reserved on audio discs */
/* the video side keeps the wanted sub-picture stream there */
/* so the same bits are used here */
int audio_nav_spu_stream(const audio_nav_t *audio) {
  int stream;

  if(!audio)
    return -1;

  if(audio->source == DVDNAV_DVDA_SOURCE_VIDEO)
    return -1;

  if(audio->source != DVDNAV_DVDA_SOURCE_STILL
     || audio->still_spu_count < 1)
    return -1;

  stream = audio->registers.SPRM[2] & 0x1f;
  if(stream >= audio->still_spu_count)
    stream = 0;

  /* bit 7 is how the video side says forced display only */
  return (audio->registers.SPRM[2] & 0x40) ? stream : (stream | 0x80);
}

int audio_nav_palette(const audio_nav_t *audio, uint32_t *dest) {
  const pgc_t *pgc;

  if(!audio)
    return 0;

  if(audio->source == DVDNAV_DVDA_SOURCE_STILL) {
    if(!audio->amgi || !audio->amgi->asvs_mat)
      return 0;
    memcpy(dest, audio->amgi->asvs_mat->sp_plt,
           AUDIO_PALETTE_SIZE * sizeof(*dest));
    return 1;
  }

  pgc = audio_menu_page(audio, audio->page);
  if(!pgc)
    return 0;
  memcpy(dest, pgc->palette, AUDIO_PALETTE_SIZE * sizeof(*dest));
  return 1;
}

void audio_nav_describe(const audio_nav_t *audio,
                        dvdnav_dvda_source_event_t *state) {
  memset(state, 0, sizeof(*state));
  state->source = audio->source;
  if(audio->interactive)
    state->flags |= DVDNAV_DVDA_INTERACTIVE;

  if(audio->still_count > 0
     && (audio->source == DVDNAV_DVDA_SOURCE_AUDIO
         || audio->source == DVDNAV_DVDA_SOURCE_STILL)) {
    state->flags |= DVDNAV_DVDA_KEEP_VIDEO | DVDNAV_DVDA_KEEP_AUDIO;
    if(audio->source == DVDNAV_DVDA_SOURCE_AUDIO)
      state->flags |= DVDNAV_DVDA_KEEP_SPU;
    if(audio->restart_time)
      state->flags |= DVDNAV_DVDA_RESET_PTS;
  } else {
    state->flags |= DVDNAV_DVDA_RESET_PTS;
  }
}

static void audio_nav_unload(audio_nav_t *audio) {
  if(audio->vm) {
    audio->vm->vmgi = NULL;
    vm_free_vm(audio->vm);
    audio->vm = NULL;
  }
  audio_text_free(audio);
  audio_title_close(audio);
  audio_title_chapters_free(audio);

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

static int audio_nav_table_has_audio(const tracks_info_table_t *table) {
  if(!table || !table->tracks_info)
    return 0;

  for(int i = 0; i < table->nr_of_titles; i++)
    if(audio_nav_title_is_audio(&table->tracks_info[i]))
      return 1;

  return 0;
}

static const tracks_info_table_t *audio_nav_public_title_table(const audio_nav_t *audio) {
  const tracks_info_table_t *aott;

  if(!audio || !audio->amgi)
    return NULL;

  if(audio->title_table == 1)
    return audio->amgi->info_table_first_sector;

  aott = audio->amgi->info_table_second_sector;
  if(audio_nav_table_has_audio(aott))
    return aott;

  return audio->amgi->info_table_first_sector;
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
    if(audio_nav_title_is_audio(&table->tracks_info[i]))
      count++;

  return count;
}

const track_info_t *audio_nav_title(const audio_nav_t *audio, int title) {
  const tracks_info_table_t *table = audio_nav_public_title_table(audio);
  int seen = 0;

  if(!table || !table->tracks_info || title < 1)
    return NULL;

  for(int i = 0; i < table->nr_of_titles; i++) {
    if(!audio_nav_title_is_audio(&table->tracks_info[i]))
      continue;
    if(++seen == title)
      return &table->tracks_info[i];
  }

  return NULL;
}

int audio_nav_disc_title(const audio_nav_t *audio, int number, int part) {
  const tracks_info_table_t *table = audio_nav_public_title_table(audio);
  int seen = 0, first = 0;

  if(!table || !table->tracks_info || number < 1)
    return number;

  for(int i = 0; i < table->nr_of_titles; i++) {
    const track_info_t *row = &table->tracks_info[i];

    if(!audio_nav_title_is_audio(row))
      continue;
    seen++;
    if((row->type_and_rank & TRACK_NUMBER_MASK) != number)
      continue;
    if(!first)
      first = seen;
    if(part < 1 || row->nr_chapters_in_title >= part)
      return seen;
  }

  return first ? first : number;
}

const track_info_t *audio_nav_call_title(const audio_nav_t *audio,
                                         int number, int part, int *program) {
  const tracks_info_table_t *table;
  const track_info_t *first = NULL;

  *program = part >= 1 ? part : 1;
  if(!audio || !audio->amgi || number < 1)
    return NULL;

  table = audio->amgi->info_table_first_sector;
  if(!table || !table->tracks_info)
    table = audio_nav_public_title_table(audio);
  if(!table || !table->tracks_info)
    return NULL;

  for(int i = 0; i < table->nr_of_titles; i++) {
    const track_info_t *row = &table->tracks_info[i];

    if(row->type_and_rank == 0)
      continue;
    if(audio_nav_title_group(row) != number)
      continue;
    if(!first)
      first = row;
    if(part < 1 || row->nr_chapters_in_title >= part) {
      *program = part >= 1 ? part : 1;
      return row;
    }
    part -= row->nr_chapters_in_title;
  }

  *program = 1;
  return first;
}

int audio_nav_title_group(const track_info_t *row) {
  return row ? row->type_and_rank & TRACK_NUMBER_MASK : 0;
}

int audio_nav_title_returns_to_menu(const track_info_t *row) {
  return row && (row->type_and_rank & 0x40) != 0;
}

static int audio_nav_group_span(const audio_nav_t *audio, int title,
                                int *first, int *last) {
  const track_info_t *row = audio_nav_title(audio, title);
  int count = audio_nav_title_count(audio);
  int group;

  if(!row)
    return 0;

  group = audio_nav_title_group(row);
  *first = *last = title;
  while(*first > 1 && audio_nav_title_group(audio_nav_title(audio, *first - 1)) == group)
    (*first)--;
  while(*last < count && audio_nav_title_group(audio_nav_title(audio, *last + 1)) == group)
    (*last)++;
  return 1;
}

int audio_nav_group_track(const audio_nav_t *audio, int title, int program) {
  int first, last, track = program;

  if(!audio_nav_group_span(audio, title, &first, &last))
    return 0;

  for(int before = first; before < title; before++)
    track += audio_nav_part_count(audio, before);
  return track;
}

int audio_nav_locate_track(const audio_nav_t *audio, int title, int track,
                           int *to_title, int *to_program) {
  int first, last;

  if(track < 1 || !audio_nav_group_span(audio, title, &first, &last))
    return 0;

  for(int t = first; t <= last; t++) {
    int parts = audio_nav_part_count(audio, t);

    if(track <= parts) {
      *to_title = t;
      *to_program = track;
      return 1;
    }
    track -= parts;
  }
  return 0;
}

int audio_nav_next_in_group(const audio_nav_t *audio, int title) {
  int first, last;

  if(!audio_nav_group_span(audio, title, &first, &last) || title >= last)
    return 0;
  return title + 1;
}

void audio_nav_resume_store(audio_nav_t *audio) {
  if(!audio || audio->source == DVDNAV_DVDA_SOURCE_MENU || audio->title < 1)
    return;

  audio->resume_valid = 1;
  audio->resume_title = audio->title;
  audio->resume_program = audio->program;
  audio->resume_button = audio->button;
}

int audio_nav_resume(audio_nav_t *audio) {
  int title, program;

  if(!audio || !audio->resume_valid)
    return 0;

  title = audio->resume_title;
  program = audio->resume_program;
  audio->resume_valid = 0;
  return audio_title_play(audio, title, program) == AUDIO_STEP_AGAIN;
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
