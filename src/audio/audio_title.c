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

#include <stdlib.h>
#include <string.h>

#include <dvdread/dvd_reader.h>
#include <dvdread/ifo_read.h>
#include <dvdread/ifo_types.h>

#include "audio_nav.h"

/* two mixes list the title twice */
/* the top bit marks the one to play */
#define ATS_TITLE_PRIMARY 0x80
#define ATS_TITLE_NUMBER  0x7f

#define PROGRAM_TIME_RESTARTS 0x40

const atsi_title_record_t *audio_title_record(const audio_nav_t *audio) {
  const atsi_title_table_t *table;

  if(!audio || !audio->atsi || !audio->atsi->atsi_title_table)
    return NULL;

  table = audio->atsi->atsi_title_table;
  if(audio->record < 1 || audio->record > table->nr_titles
     || !table->atsi_title_row_tables)
    return NULL;

  return &table->atsi_title_row_tables[audio->record - 1];
}

static int audio_title_find_record(const atsi_title_table_t *table, int number) {
  int secondary = 0;

  if(!table || !table->atsi_index_rows)
    return 0;

  for(int i = 0; i < table->nr_titles; i++) {
    int index = table->atsi_index_rows[i].srp_index;

    if((index & ATS_TITLE_NUMBER) != number)
      continue;
    if(index & ATS_TITLE_PRIMARY)
      return i + 1;
    if(!secondary)
      secondary = i + 1;
  }

  return secondary;
}

static int audio_title_program_cells(const atsi_title_record_t *record,
                                     int program, int *first, int *last) {
  if(!record || !record->atsi_track_timestamp_rows
     || program < 1 || program > record->nr_tracks)
    return 0;

  *first = record->atsi_track_timestamp_rows[program - 1].track_number_in_title;
  if(program < record->nr_tracks)
    *last = record->atsi_track_timestamp_rows[program].track_number_in_title - 1;
  else
    *last = record->nr_pointer_records;

  return *first >= 1 && *last <= record->nr_pointer_records && *last >= *first;
}

static const asvs_mat_t *audio_still_mat(const audio_nav_t *audio) {
  return audio && audio->amgi ? audio->amgi->asvs_mat : NULL;
}

static int audio_still_total(const asvs_mat_t *mat) {
  int total = 0;

  for(unsigned i = 0; i < mat->asvs_nr_of_asvus && i < ASVU_GI_MAX_SIZE; i++)
    total += mat->asvu_gi[i].asv_ns;

  return total;
}

#define ASVU_ATR_COUNT 4

static int audio_still_sector_of(const asvs_mat_t *mat, int still,
                                 uint32_t *sector) {
  if(still < 1 || !mat->asv_srpt || still > audio_still_total(mat))
    return 0;

  for(unsigned i = 0; i < mat->asvs_nr_of_asvus && i < ASVU_GI_MAX_SIZE; i++) {
    const asvu_gi_t *unit = &mat->asvu_gi[i];

    if(still < unit->first_abs_asvn || still >= unit->first_abs_asvn + unit->asv_ns)
      continue;

    *sector = unit->asvu_sa + mat->asv_srpt[still - 1].offset;
    return 1;
  }

  return 0;
}

static const ats_pg_asv_pbi_srp_t *audio_still_program(const audio_nav_t *audio) {
  const atsi_title_record_t *record = audio_title_record(audio);

  if(!record || !record->ats_pg_asv_pbi_srp || !record->dlist
     || audio->program < 1 || audio->program > record->nr_tracks)
    return NULL;

  return &record->ats_pg_asv_pbi_srp[audio->program - 1];
}

/* start_value and end_value are byte offsets into the display list table */
/* they count from the start of the whole table so the program entries come first */
static int audio_still_records(const audio_nav_t *audio, int *first, int *count) {
  const atsi_title_record_t *record = audio_title_record(audio);
  const ats_pg_asv_pbi_srp_t *program = audio_still_program(audio);
  unsigned table;

  if(!record || !program || program->end_value < program->start_value)
    return 0;

  table = (unsigned)record->nr_tracks * ATS_PG_ASV_PBI_SRP_SIZE;
  if(program->start_value < table
     || (program->start_value - table) % ASV_DLIST_SIZE != 0
     || (program->end_value + 1u - program->start_value) % ASV_DLIST_SIZE != 0)
    return 0;

  *first = (int)((program->start_value - table) / ASV_DLIST_SIZE);
  *count = (int)((program->end_value + 1u - program->start_value) / ASV_DLIST_SIZE);
  return *count > 0;
}

/* the low 3 bits of the attribute say which sub-pictures exist */
/* 011 is 4:3 only so one stream and 101 or 110 is wide plus one other so two */
/* 111 is wide and both others so three */
static int audio_still_spu_streams(const asvs_mat_t *mat, const asvu_gi_t *unit) {
  if(unit->asvu_atrn >= ASVU_ATR_COUNT)
    return 0;

  switch(mat->asvu_atr[unit->asvu_atrn] & 0x07) {
  case 0x03: return 1;
  case 0x05: return 2;
  case 0x06: return 2;
  case 0x07: return 3;
  default:   return 0;
  }
}

static int audio_still_names_program(const audio_nav_t *audio, int index) {
  const atsi_title_record_t *record = audio_title_record(audio);
  const asv_dlist_t *entry;

  if(!record || !record->dlist || index < 0 || index >= audio->still_count)
    return 0;

  entry = &record->dlist[audio->still_first + index];
  return entry->track_nr == 0 || entry->track_nr == audio->program;
}

static uint32_t audio_still_timing(const audio_nav_t *audio, int index) {
  const atsi_title_record_t *record = audio_title_record(audio);

  if(!record || !record->dlist || index < 0 || index >= audio->still_count)
    return 0;

  return record->dlist[audio->still_first + index].display_timing;
}

static int audio_still_entry_record(const audio_nav_t *audio) {
  int best = -1;

  for(int i = 0; i < audio->still_count; i++) {
    if(!audio_still_names_program(audio, i))
      continue;
    if(audio->still_browsed)
      return i;
    if(best < 0 || audio_still_timing(audio, i) < audio_still_timing(audio, best))
      best = i;
  }

  return best < 0 ? 0 : best;
}

static int audio_still_open(audio_nav_t *audio, int index);

/* every bit set is the held marker */
/* this value is not defined so this is only a guard */
#define AUDIO_STILL_HELD 0xffffffffu

static int audio_still_index_at_pts(const audio_nav_t *audio) {
  int64_t pts;
  int best;

  if(!audio || audio->still_count < 1)
    return -1;
  if(audio->still_browsed)
    return audio->still_index;

  pts = audio_title_current_pts(audio);
  best = audio_still_entry_record(audio);
  for(int i = 0; i < audio->still_count; i++) {
    uint32_t timing;

    if(!audio_still_names_program(audio, i))
      continue;
    timing = audio_still_timing(audio, i);
    if(timing == AUDIO_STILL_HELD || (int64_t)timing > pts)
      continue;
    if(best < 0 || timing >= audio_still_timing(audio, best))
      best = i;
  }

  return best;
}

static void audio_still_sync(audio_nav_t *audio) {
  int index = audio_still_index_at_pts(audio);

  if(index >= 0)
    audio_still_open(audio, index);
}

int audio_still_due(audio_nav_t *audio) {
  int64_t pts;
  int due = -1;

  if(!audio || audio->still_count < 1)
    return -1;

  pts = audio_title_current_pts(audio);

  if(audio->still_browsed) {
    if(!audio->still_hold)
      return -1;
    if(pts < audio->still_since) {
      audio->still_since = pts;
      return -1;
    }
    if(pts - audio->still_since < audio->still_hold)
      return -1;
    if(audio->still_order)
      return audio->still_index;
    if(audio->still_count < 2)
      return -1;
    return audio->still_index + 1 < audio->still_count ? audio->still_index + 1 : 0;
  }

  if(audio->still_count < 2)
    return -1;

  /* a shared run interleaves the programs */
  /* take the latest due still or a seek walks every picture in between */
  for(int next = audio->still_index + 1; next < audio->still_count; next++) {
    uint32_t timing;

    if(!audio_still_names_program(audio, next))
      continue;
    timing = audio_still_timing(audio, next);
    if(timing == AUDIO_STILL_HELD)
      continue;
    if(pts >= (int64_t)timing)
      due = next;
  }

  return due;
}

#define ASV_FRAME_TICKS_NTSC 3003
#define ASV_FRAME_TICKS_PAL  3600

static void audio_still_shuffle(audio_nav_t *audio, const asvu_gi_t *unit) {
  int n = unit->asv_ns > 99 ? 99 : unit->asv_ns;

  for(int i = 0; i < n; i++)
    audio->still_perm[i] = i + 1;
  for(int i = n - 1; i > 0; i--) {
    int j = rand() % (i + 1);
    uint8_t swap = audio->still_perm[i];

    audio->still_perm[i] = audio->still_perm[j];
    audio->still_perm[j] = swap;
  }
}

static int audio_still_pick(audio_nav_t *audio, const asvu_gi_t *unit) {
  int n = unit->asv_ns > 99 ? 99 : unit->asv_ns;
  int slot = audio->still_slot++;

  if(n < 1)
    return 0;
  if(audio->still_order == 2)
    return 1 + rand() % n;
  if(slot > 0 && slot % n == 0)
    audio_still_shuffle(audio, unit);
  return audio->still_perm[slot % n];
}

static int audio_still_pal(const asvs_mat_t *mat, const asvu_gi_t *unit) {
  return unit->asvu_atrn < ASVU_ATR_COUNT
         && ((mat->asvu_atr[unit->asvu_atrn] >> 12) & 3) == 1;
}

static int64_t audio_still_hold_ticks(const asvs_mat_t *mat, const asvu_gi_t *unit,
                                      const asv_dlist_t *entry) {
  uint32_t longest = entry->display_timing >> 16;
  uint32_t shortest = entry->display_timing & 0xffff;
  int pal = audio_still_pal(mat, unit);
  uint32_t frames;

  if(!longest && !shortest)
    return 0;
  if(shortest > longest)
    shortest = longest;
  frames = shortest + (longest > shortest ? (uint32_t)rand() % (longest - shortest + 1) : 0);
  return (int64_t)frames * (pal ? ASV_FRAME_TICKS_PAL : ASV_FRAME_TICKS_NTSC);
}

static int audio_still_open(audio_nav_t *audio, int index) {
  const atsi_title_record_t *record = audio_title_record(audio);
  const ats_pg_asv_pbi_srp_t *program = audio_still_program(audio);
  const asvs_mat_t *mat = audio_still_mat(audio);
  const asv_dlist_t *entry;
  const asvu_gi_t *unit;
  uint32_t next;
  int still, asvn;

  if(!record || !program || !mat || index < 0 || index >= audio->still_count)
    return 0;
  if(program->asvu_n < 1 || program->asvu_n > mat->asvs_nr_of_asvus)
    return 0;

  entry = &record->dlist[audio->still_first + index];
  unit = &mat->asvu_gi[program->asvu_n - 1];
  asvn = audio->still_order ? audio_still_pick(audio, unit) : entry->asv_number;
  still = unit->first_abs_asvn + asvn - 1;

  if(!audio_still_sector_of(mat, still, &audio->still_block))
    return 0;
  if(audio_still_sector_of(mat, still + 1, &next) && next > audio->still_block)
    audio->still_last = next - 1;
  else
    audio->still_last = mat->asv_ea;

  if(audio->still_last < audio->still_block)
    return 0;

  audio->still_index = index;
  audio->registers.SPRM[24] = (uint16_t)(((audio->still_order ? 1 : index + 1) & 0x7f) << 8
                                         | (asvn & 0xff));
  audio->button = entry->fosl_btnn;
  audio->registers.SPRM[8] = (uint16_t)(audio->button << 10);
  audio->still_hold = audio->still_browsed ? audio_still_hold_ticks(mat, unit, entry) : 0;
  audio->still_frame_ticks = audio_still_pal(mat, unit) ? ASV_FRAME_TICKS_PAL : ASV_FRAME_TICKS_NTSC;
  audio->still_effect[0] = entry->start_effect.mode;
  audio->still_effect[1] = entry->start_effect.period;
  audio->still_effect[2] = entry->end_effect.mode;
  audio->still_effect[3] = entry->end_effect.period;
  audio->still_since = audio_title_current_pts(audio);

  audio->still_spu_count = audio_still_spu_streams(mat, unit);
  audio->interactive = entry->fosl_btnn != 0 || audio->still_spu_count > 0;
  audio->source = DVDNAV_DVDA_SOURCE_STILL;
  audio->state_sent = 0;
  audio->palette_pending = 1;
  return 1;
}

void audio_still_start_button(audio_nav_t *audio, const pci_t *pci) {
  if(!audio || !pci->hli.hl_gi.hli_ss || pci->hli.hl_gi.btn_ns == 0)
    return;

  audio->interactive = 1;
  if(audio->button < 1)
    audio->button = pci->hli.hl_gi.fosl_btnn;
  if(audio->button < 1)
    audio->button = 1;
  if(audio->button > pci->hli.hl_gi.btn_ns)
    audio->button = pci->hli.hl_gi.btn_ns;
  audio->registers.SPRM[8] = (uint16_t)(audio->button << 10);
}

static int audio_still_start(audio_nav_t *audio) {
  const ats_pg_asv_pbi_srp_t *program;

  audio->still_count = 0;
  audio->registers.SPRM[24] = 0;
  if(!audio_still_mat(audio) || !audio_still_records(audio, &audio->still_first,
                                                     &audio->still_count))
    return 0;

  program = audio_still_program(audio);
  if(!program || program->dmod.order == 1)
    goto fail;
  audio->still_browsed = program->dmod.timing != 0;
  audio->still_order = program->dmod.order;
  audio->still_slot = 0;
  if(audio->still_order == 3) {
    const asvs_mat_t *mat = audio_still_mat(audio);

    if(program->asvu_n < 1 || program->asvu_n > mat->asvs_nr_of_asvus)
      goto fail;
    audio_still_shuffle(audio, &mat->asvu_gi[program->asvu_n - 1]);
  }

  if(!audio->stills) {
    audio->stills = DVDOpenFile(audio->dvd, 1, DVD_READ_MENU_VOBS);
    if(!audio->stills)
      goto fail;
  }

  if(!audio_still_open(audio, audio_still_entry_record(audio)))
    goto fail;
  return 1;

fail:
  audio->still_count = 0;
  return 0;
}

int audio_still_show(audio_nav_t *audio, int number) {
  if(!audio || !audio->stills || number < 1 || number > audio->still_count)
    return 0;

  return audio_still_open(audio, number - 1);
}

int audio_still_move(audio_nav_t *audio, int step) {
  int index;

  if(!audio || audio->still_count < 1 || !audio->stills)
    return 0;

  if(audio->still_order && audio->still_browsed) {
    if(!step)
      audio->still_slot = 0;
    else if(step < 0)
      audio->still_slot = audio->still_slot > 2 ? audio->still_slot - 2 : 0;
    return audio_still_open(audio, audio->still_index);
  }

  index = step ? audio->still_index + step : 0;
  if(step && !audio->still_browsed)
    return 0;
  if(step > 0 && index >= audio->still_count)
    index = 0;
  if(index < 0 || index >= audio->still_count)
    return 0;

  return audio_still_open(audio, index);
}

int audio_still_link_move(audio_nav_t *audio, int step) {
  if(audio_still_move(audio, step))
    return 1;

  /* the link wraps backward from the first picture */
  /* the user operation does not */
  if(step < 0 && audio->still_browsed && !audio->still_order
     && audio->still_count > 0)
    return audio_still_open(audio, audio->still_count - 1);

  return 0;
}

audio_step_t audio_still_step(audio_nav_t *audio, uint32_t *sector) {
  if(!audio || !audio->stills)
    return AUDIO_STEP_ERROR;

  if(audio->still_block <= audio->still_last) {
    *sector = audio->still_block++;
    return AUDIO_STEP_BLOCK;
  }

  audio->source = DVDNAV_DVDA_SOURCE_AUDIO;
  audio->state_sent = 0;
  return AUDIO_STEP_AGAIN;
}

static int audio_title_enter_cell(audio_nav_t *audio, int cell) {
  const atsi_title_record_t *record = audio_title_record(audio);

  if(!record || !record->atsi_track_pointer_rows
     || cell < 1 || cell > record->nr_pointer_records)
    return 0;

  audio->pts_valid = 0;
  audio->cell = cell;
  audio->block = record->atsi_track_pointer_rows[cell - 1].start_sector;
  audio->cell_last = record->atsi_track_pointer_rows[cell - 1].end_sector;
  audio->cell_sent = 0;
  return audio->cell_last >= audio->block;
}

static int audio_title_enter_program(audio_nav_t *audio, int program) {
  const atsi_title_record_t *record = audio_title_record(audio);
  int first, last;

  if(!audio_title_program_cells(record, program, &first, &last))
    return 0;

  audio->program = program;
  audio->registers.SPRM[7] = (uint16_t)program;
  audio->program_last = last;
  audio->restart_time =
    (record->atsi_track_timestamp_rows[program - 1].prog_alloc_flags
     & PROGRAM_TIME_RESTARTS) != 0;

  if(!audio_title_enter_cell(audio, first))
    return 0;

  audio_still_start(audio);
  return 1;
}

void audio_title_close(audio_nav_t *audio) {
  if(!audio)
    return;

  if(audio->aob) {
    DVDCloseFile(audio->aob);
    audio->aob = NULL;
  }
  if(audio->simple) {
    audio_simple_free(audio->simple);
    audio->simple = NULL;
    audio->atsi = NULL;
  }
  if(audio->atsi) {
    ifoClose(audio->atsi);
    audio->atsi = NULL;
  }
  if(audio->stills) {
    DVDCloseFile(audio->stills);
    audio->stills = NULL;
  }
  audio->vts = 0;
  audio->vts_ttn = 0;
  audio->video_vm = 0;
  audio->video_started = 0;
  audio->video_ttn = 0;
  audio->video_part = 0;
  audio->ats = 0;
  audio->record = 0;
  audio->title = 0;
  audio->still_count = 0;
}

static audio_step_t audio_title_play_video(audio_nav_t *audio, int title,
                                           const track_info_t *row, int part) {
  if(!audio->video)
    return AUDIO_STEP_ERROR;

  audio_title_close(audio);

  audio->vts = row->group_property;
  audio->vts_ttn = row->title_property;
  audio->video_part = part >= 1 ? part : 1;
  audio->video_vm = 1;
  audio->video_started = 0;
  audio->video_ttn = 0;
  audio->title = title;
  audio->program = audio->video_part;
  audio->source = DVDNAV_DVDA_SOURCE_VIDEO;
  audio->interactive = 0;
  audio->state_sent = 0;
  audio->button = 0;
  audio->still_seconds = 0;
  audio->still_count = 0;
  audio->link_pending = 0;
  audio->spins = 0;
  audio->hop_pending = 0;
  audio->palette_pending = 0;
  audio->hl_pending = 0;
  return AUDIO_STEP_AGAIN;
}

static int audio_title_public_index(const audio_nav_t *audio,
                                    const track_info_t *row) {
  int n;

  if(!row || !audio_nav_title_is_audio(row))
    return 0;

  n = audio_nav_title_count(audio);
  for(int i = 1; i <= n; i++) {
    const track_info_t *pub = audio_nav_title(audio, i);

    if(pub && pub->group_property == row->group_property
       && pub->title_property == row->title_property)
      return i;
  }

  return 0;
}

static int audio_simple_chapters_before(const audio_nav_t *audio, const track_info_t *row) {
  const tracks_info_table_t *table = audio->amgi ? audio->amgi->info_table_first_sector : NULL;
  int before = 0;

  for(int i = 0; table && table->tracks_info && i < table->nr_of_titles; i++) {
    const track_info_t *other = &table->tracks_info[i];

    if(audio_nav_title_is_audio(other) && other->group_property == row->group_property
       && other->title_property < row->title_property)
      before += other->nr_chapters_in_title;
  }
  return before;
}

static audio_step_t audio_title_play_row(audio_nav_t *audio,
                                         const track_info_t *row,
                                         int part, int title) {
  const atsi_title_record_t *record;

  if(!row)
    return AUDIO_STEP_ERROR;

  if(!audio_nav_title_is_audio(row))
    return audio_title_play_video(audio, title, row, part);

  audio_title_close(audio);

  audio->atsi = ifoOpen(audio->dvd, row->group_property);
  if(!audio->atsi || audio->atsi->ifo_format != IFO_AUDIO
     || !audio->atsi->atsi_title_table) {
    if(audio->atsi)
      ifoClose(audio->atsi);
    audio->simple = audio_simple_build(audio->amgi ? audio->amgi->samg_mat : NULL,
                                       row->group_property, row->title_property,
                                       audio_simple_chapters_before(audio, row),
                                       row->nr_chapters_in_title);
    audio->atsi = audio->simple ? &audio->simple->handle : NULL;
    if(!audio->atsi)
      goto fail;
  }

  audio->ats = row->group_property;
  audio->record = audio_title_find_record(audio->atsi->atsi_title_table,
                                          row->title_property);
  record = audio_title_record(audio);
  if(!record)
    goto fail;

  audio->aob = DVDOpenFile(audio->dvd, audio->ats, DVD_READ_TITLE_VOBS);
  if(!audio->aob)
    goto fail;

  if(!audio_title_enter_program(audio, part >= 1 ? part : 1))
    goto fail;

  audio->title = title;
  /* the still overlay command 0x61 copies SPRM 23 into GPRM 7 for the album menu */
  /* SPRM 23 is meant to be the track number but this holds the title number */
  audio->registers.SPRM[23] = (uint16_t)title;
  audio->registers.SPRM[21] = (uint16_t)audio_nav_title_group(row);
  audio->registers.SPRM[22] = (uint16_t)title;
  audio->still_seconds = 0;
  audio->link_pending = 0;
  audio->spins = 0;
  if(audio->source != DVDNAV_DVDA_SOURCE_STILL) {
    audio->source = audio->atsi->atsi_mat->vts_sa != 0
                    ? DVDNAV_DVDA_SOURCE_VIDEO
                    : DVDNAV_DVDA_SOURCE_AUDIO;
    audio->interactive = 0;
    audio->button = 0;
  }
  audio->state_sent = 0;
  audio->restart_time = 1;

  return AUDIO_STEP_AGAIN;

fail:
  audio_title_close(audio);
  return AUDIO_STEP_ERROR;
}

audio_step_t audio_title_play(audio_nav_t *audio, int title, int part) {
  return audio_title_play_row(audio, audio_nav_title(audio, title), part, title);
}

audio_step_t audio_title_call(audio_nav_t *audio, int number, int part) {
  int program;
  const track_info_t *row = audio_nav_call_title(audio, number, part, &program);
  int title;

  if(!row)
    return AUDIO_STEP_ERROR;

  /* only audio titles are in the public list from 1 to N */
  /* video titles are not and title 0 would read as the album menu while the video plays */
  title = audio_nav_title_is_audio(row)
          ? audio_title_public_index(audio, row)
          : number;
  return audio_title_play_row(audio, row, program, title);
}

static int audio_title_span_position(const audio_nav_t *audio,
                                     int first, int last,
                                     uint32_t *pos, uint32_t *len) {
  const atsi_title_record_t *record = audio_title_record(audio);

  *pos = 0;
  *len = 0;
  if(!record || !record->atsi_track_pointer_rows
     || first < 1 || last > record->nr_pointer_records || last < first)
    return 0;

  for(int cell = first; cell <= last; cell++) {
    const atsi_track_pointer_t *row = &record->atsi_track_pointer_rows[cell - 1];
    uint32_t span = row->end_sector - row->start_sector + 1;

    if(cell < audio->cell)
      *pos += span;
    else if(cell == audio->cell && audio->block > row->start_sector)
      *pos += audio->block - row->start_sector;
    *len += span;
  }

  return *len > 0;
}

static int audio_title_program_sectors(const atsi_title_record_t *record,
                                       int program, uint32_t *len) {
  int first, last;

  *len = 0;
  if(!audio_title_program_cells(record, program, &first, &last)
     || !record->atsi_track_pointer_rows)
    return 0;

  for(int cell = first; cell <= last; cell++) {
    const atsi_track_pointer_t *row = &record->atsi_track_pointer_rows[cell - 1];

    if(row->end_sector < row->start_sector)
      return 0;
    *len += row->end_sector - row->start_sector + 1;
  }

  return *len > 0;
}

uint32_t audio_title_program_pts(const audio_nav_t *audio) {
  const atsi_title_record_t *record;

  record = audio_title_record(audio);

  if(!record || !record->atsi_track_timestamp_rows
     || audio->program < 1 || audio->program > record->nr_tracks)
    return 0;

  return record->atsi_track_timestamp_rows[audio->program - 1].length_pts_of_track;
}

uint32_t audio_title_length_pts(const audio_nav_t *audio) {
  const atsi_title_record_t *record = audio_title_record(audio);
  uint32_t length = 0;

  if(!record)
    return 0;
  if(record->length_pts)
    return record->length_pts;
  if(!record->atsi_track_timestamp_rows)
    return 0;

  for(int i = 0; i < record->nr_tracks; i++)
    length += record->atsi_track_timestamp_rows[i].length_pts_of_track;
  return length;
}

int64_t audio_title_current_pts(const audio_nav_t *audio) {
  const atsi_title_record_t *record = audio_title_record(audio);
  uint32_t pos, len, length = audio_title_program_pts(audio);
  int first, last;

  if(audio->pts_valid)
    return audio->pts_real > length && length ? length : audio->pts_real;

  if(!length || !audio_title_program_cells(record, audio->program, &first, &last)
     || !audio_title_span_position(audio, first, last, &pos, &len) || !len)
    return 0;

  return (int64_t)length * pos / len;
}

int64_t audio_title_elapsed_pts(const audio_nav_t *audio) {
  const atsi_title_record_t *record = audio_title_record(audio);
  int64_t elapsed = 0;

  if(!record || !record->atsi_track_timestamp_rows
     || (audio->source != DVDNAV_DVDA_SOURCE_AUDIO
         && audio->source != DVDNAV_DVDA_SOURCE_STILL))
    return 0;

  for(int i = 0; i < audio->program - 1 && i < record->nr_tracks; i++)
    elapsed += record->atsi_track_timestamp_rows[i].length_pts_of_track;

  return elapsed + audio_title_current_pts(audio);
}

uint32_t audio_title_chapter_times(const atsi_title_record_t *record,
                                   uint64_t **times, uint64_t *duration) {
  uint32_t n;
  uint64_t acc = 0;

  *times = NULL;
  *duration = 0;
  if(!record || !record->atsi_track_timestamp_rows || record->nr_tracks < 1)
    return 0;

  n = record->nr_tracks;
  *times = calloc(n, sizeof(**times));
  if(!*times)
    return 0;

  *duration = record->length_pts;
  for(uint32_t i = 0; i < n; i++) {
    acc += record->atsi_track_timestamp_rows[i].length_pts_of_track;
    (*times)[i] = acc;
  }
  if(!*duration)
    *duration = acc;
  return n;
}

static uint32_t audio_title_read_chapters(audio_nav_t *audio, int title,
                                           uint64_t **times, uint64_t *duration) {
  const track_info_t *row;
  const atsi_title_record_t *record = NULL;
  ifo_handle_t *atsi = NULL;
  uint32_t n = 0;

  *times = NULL;
  *duration = 0;
  row = audio_nav_title(audio, title);
  if(!row)
    return 0;

  *duration = row->len_audio_zone_pts;
  n = row->nr_chapters_in_title;
  if(!audio_nav_title_is_audio(row) || n < 1)
    return 0;

  if(audio->atsi && audio->ats == row->group_property
     && audio->record >= 1 && audio->atsi->atsi_title_table
     && audio_title_find_record(audio->atsi->atsi_title_table,
                                row->title_property) == audio->record)
    record = audio_title_record(audio);
  else if(audio->dvd) {
    atsi = ifoOpen(audio->dvd, row->group_property);
    if(atsi && atsi->ifo_format == IFO_AUDIO && atsi->atsi_title_table) {
      int rec = audio_title_find_record(atsi->atsi_title_table,
                                        row->title_property);

      if(rec >= 1 && rec <= atsi->atsi_title_table->nr_titles)
        record = &atsi->atsi_title_table->atsi_title_row_tables[rec - 1];
    }
  }

  if(record) {
    uint64_t *program_times = NULL;
    uint64_t program_duration = 0;
    uint32_t programs = audio_title_chapter_times(record, &program_times,
                                                  &program_duration);

    if(programs) {
      if(n > programs)
        n = programs;
      *times = program_times;
      *duration = program_duration;
      if(n < programs) {
        uint64_t *cut = realloc(*times, n * sizeof(*cut));

        if(cut)
          *times = cut;
      }
    }
  }

  if(atsi)
    ifoClose(atsi);
  return *times ? n : 0;
}

int audio_title_move_cell(audio_nav_t *audio, int step) {
  const atsi_title_record_t *record = audio_title_record(audio);
  int first, last, cell;

  if(!record || !audio_title_program_cells(record, audio->program, &first, &last))
    return 0;

  if(!step)
    return audio_title_enter_cell(audio, first);

  cell = audio->cell + step;
  if(cell > last)
    return audio_title_enter_program(audio, audio->program + 1);
  if(cell < first) {
    if(audio->program <= 1)
      return 1;
    if(!audio_title_enter_program(audio, audio->program - 1))
      return 0;
    if(audio->cell != audio->program_last)
      return audio_title_enter_cell(audio, audio->program_last);
    return 1;
  }

  return audio_title_enter_cell(audio, cell);
}

int audio_title_position(const audio_nav_t *audio, uint32_t *pos, uint32_t *len) {
  const atsi_title_record_t *record = audio_title_record(audio);

  *pos = 0;
  *len = 0;

  if(audio->source == DVDNAV_DVDA_SOURCE_MENU) {
    *len = 1;
    return 1;
  }

  if((audio->source != DVDNAV_DVDA_SOURCE_AUDIO
      && audio->source != DVDNAV_DVDA_SOURCE_STILL) || !record)
    return 0;

  /* chapter marks are PTS and sectors are not a constant share of the title */
  *pos = (uint32_t)audio_title_elapsed_pts(audio);
  *len = audio_title_length_pts(audio);
  if(*len && *pos > *len)
    *pos = *len;
  return *len > 0;
}

static int audio_pack_pts(const uint8_t *block, uint32_t *pts);

#define SEEK_TRIES 6
#define SEEK_TOLERANCE 4500
#define SEEK_PACKS_AHEAD 8

static int audio_title_locate(const atsi_title_record_t *record, int first, int last,
                              uint32_t sector_off, int *cell_out, uint32_t *block) {
  for(int cell = first; cell <= last; cell++) {
    const atsi_track_pointer_t *row = &record->atsi_track_pointer_rows[cell - 1];
    uint32_t span = row->end_sector - row->start_sector + 1;

    if(sector_off < span) {
      *cell_out = cell;
      *block = row->start_sector + sector_off;
      return 1;
    }
    sector_off -= span;
  }
  return 0;
}

static int audio_title_time_at(audio_nav_t *audio, int program, uint32_t block, int32_t *time) {
  const atsi_title_record_t *record = audio_title_record(audio);
  uint8_t buf[2048];
  uint32_t pts;

  if(!audio->aob || !record || !record->atsi_track_timestamp_rows)
    return 0;

  for(uint32_t sector = block; sector < block + SEEK_PACKS_AHEAD; sector++) {
    if(DVDReadBlocks(audio->aob, sector, 1, buf) != 1)
      return 0;
    if(audio_pack_pts(buf, &pts)) {
      *time = (int32_t)(pts - record->atsi_track_timestamp_rows[program - 1].first_pts_of_track);
      return 1;
    }
  }
  return 0;
}

/* the sector guess comes from the sector share and the stream rate is not constant */
/* so the timestamp at the guess says how far off it is and the measured rate corrects it */
static int audio_title_seek_program(audio_nav_t *audio,
                                    const atsi_title_record_t *record,
                                    int program, uint32_t sector_off,
                                    uint32_t target, uint32_t sectors) {
  int first, last, cell = 0;
  uint32_t block = 0;

  if(!audio_title_program_cells(record, program, &first, &last))
    return 0;
  if(program != audio->program && !audio_title_enter_program(audio, program))
    return 0;

  for(int tries = 0; tries < SEEK_TRIES; tries++) {
    int32_t time;
    int64_t error, adjust;

    if(!audio_title_locate(record, first, last, sector_off, &cell, &block)
       || !audio_title_time_at(audio, program, block, &time))
      break;

    error = (int64_t)target - time;
    if(error > -SEEK_TOLERANCE && error < SEEK_TOLERANCE)
      break;

    adjust = time > 0 && sector_off > 0 ? error * sector_off / time
             : error * sectors / ((int64_t)record->atsi_track_timestamp_rows[program - 1].length_pts_of_track + 1);
    if(adjust == 0)
      adjust = error > 0 ? 1 : -1;
    if(adjust < 0 && (uint64_t)-adjust > sector_off)
      adjust = -(int64_t)sector_off;
    if(adjust > 0 && sector_off + adjust >= sectors)
      adjust = sectors - 1 - sector_off;
    if(adjust == 0)
      break;
    sector_off += adjust;
  }

  if(!audio_title_locate(record, first, last, sector_off, &cell, &block))
    return 0;
  if(audio->cell != cell && !audio_title_enter_cell(audio, cell))
    return 0;
  audio->block = block;
  audio->pts_valid = 0;
  audio_still_sync(audio);
  return 1;
}

int audio_title_seek(audio_nav_t *audio, uint32_t offset) {
  const atsi_title_record_t *record = audio_title_record(audio);

  if((audio->source != DVDNAV_DVDA_SOURCE_AUDIO
      && audio->source != DVDNAV_DVDA_SOURCE_STILL) || !record
     || !record->atsi_track_timestamp_rows
     || !record->atsi_track_pointer_rows)
    return 0;

  for(int program = 1; program <= record->nr_tracks; program++) {
    uint32_t plen = record->atsi_track_timestamp_rows[program - 1].length_pts_of_track;
    uint32_t sectors = 0, sector_off = 0;

    if(program != record->nr_tracks && offset >= plen) {
      offset -= plen;
      continue;
    }
    if(!audio_title_program_sectors(record, program, &sectors))
      return 0;
    if(plen && sectors)
      sector_off = (uint32_t)((uint64_t)offset * sectors / plen);
    if(sector_off >= sectors)
      sector_off = sectors - 1;
    return audio_title_seek_program(audio, record, program, sector_off, offset, sectors);
  }

  return 0;
}

audio_step_t audio_title_step(audio_nav_t *audio, uint32_t *sector) {
  int due, next;

  if(!audio || !audio->aob)
    return AUDIO_STEP_ERROR;

  due = audio_still_due(audio);
  if(due >= 0)
    return audio_still_show(audio, due + 1) ? AUDIO_STEP_AGAIN : AUDIO_STEP_ERROR;

  if(audio->block <= audio->cell_last) {
    *sector = audio->block++;
    return AUDIO_STEP_BLOCK;
  }

  if(audio->cell < audio->program_last) {
    if(!audio_title_enter_cell(audio, audio->cell + 1))
      return AUDIO_STEP_ERROR;
    return AUDIO_STEP_AGAIN;
  }

  if(audio_title_enter_program(audio, audio->program + 1))
    return AUDIO_STEP_AGAIN;

  next = audio_nav_next_in_group(audio, audio->title);
  if(next)
    return audio_title_play(audio, next, 1);

  if(audio_menu_page_count(audio) > 0
     && (audio_nav_title_returns_to_menu(audio_nav_title(audio, audio->title))
         || audio_nav_starts_on_menu(audio)))
    return audio_menu_open_page(audio, audio_menu_entry_page(audio));

  return AUDIO_STEP_STOP;
}
audio_simple_t *audio_simple_build(const samg_mat_t *samg, int group, int title,
                                   int skip, int count) {
  audio_simple_t *simple;
  uint32_t base = 0, total = 0;
  int n = 0, skipped = 0, want = 0;

  if(!samg || !samg->samg_chapters || samg->nr_chapters < 1)
    return NULL;

  for(int i = 0; i < samg->nr_chapters; i++) {
    const samg_chapter_t *chapter = &samg->samg_chapters[i];

    if(chapter->group_num != group)
      continue;
    if(skipped++ < skip)
      continue;
    if(count && n >= count)
      break;
    if(n == 0)
      base = chapter->start_sector_1;
    n++;
  }
  if(n == 0)
    return NULL;

  simple = calloc(1, sizeof(*simple));
  if(!simple)
    return NULL;
  simple->programs = calloc(n, sizeof(*simple->programs));
  simple->cells = calloc(n, sizeof(*simple->cells));
  if(!simple->programs || !simple->cells) {
    audio_simple_free(simple);
    return NULL;
  }

  want = n;
  n = 0;
  skipped = 0;
  for(int i = 0; i < samg->nr_chapters && n < want; i++) {
    const samg_chapter_t *chapter = &samg->samg_chapters[i];

    if(chapter->group_num != group)
      continue;
    if(skipped++ < skip)
      continue;
    if(chapter->start_sector_1 < base || chapter->end_sector < chapter->start_sector_1) {
      audio_simple_free(simple);
      return NULL;
    }
    simple->programs[n].track_number_in_title = n + 1;
    simple->programs[n].first_pts_of_track = chapter->timestamp_pts;
    simple->programs[n].length_pts_of_track = chapter->chapter_len;
    simple->cells[n].cell_index = 1;
    simple->cells[n].start_sector = chapter->start_sector_1 - base;
    simple->cells[n].end_sector = chapter->end_sector - base;
    total += chapter->chapter_len;
    n++;
  }

  simple->record.nr_tracks = n;
  simple->record.nr_pointer_records = n;
  simple->record.length_pts = total;
  simple->record.atsi_track_timestamp_rows = simple->programs;
  simple->record.atsi_track_pointer_rows = simple->cells;
  simple->index.srp_index = ATS_TITLE_PRIMARY | (title & ATS_TITLE_NUMBER);
  simple->table.nr_titles = 1;
  simple->table.atsi_index_rows = &simple->index;
  simple->table.atsi_title_row_tables = &simple->record;
  simple->handle.ifo_format = IFO_AUDIO;
  simple->handle.atsi_mat = &simple->mat;
  simple->handle.atsi_title_table = &simple->table;
  return simple;
}

void audio_simple_free(audio_simple_t *simple) {
  if(!simple)
    return;
  free(simple->programs);
  free(simple->cells);
  free(simple);
}


void audio_title_chapters_free(audio_nav_t *audio) {
  free(audio->chapters_times);
  audio->chapters_times = NULL;
  audio->chapters_title = 0;
  audio->chapters_n = 0;
}

uint32_t audio_nav_describe_title(audio_nav_t *audio, int title,
                                  uint64_t **times, uint64_t *duration) {
  uint32_t n;

  *times = NULL;
  *duration = 0;
  if(audio->chapters_title == title && audio->chapters_n > 0 && audio->chapters_times) {
    n = audio->chapters_n;
    *duration = audio->chapters_duration;
    *times = malloc(n * sizeof(**times));
    if(!*times)
      return 0;
    memcpy(*times, audio->chapters_times, n * sizeof(**times));
    return n;
  }

  n = audio_title_read_chapters(audio, title, times, duration);
  audio_title_chapters_free(audio);
  audio->chapters_title = title;
  audio->chapters_n = n;
  audio->chapters_duration = *duration;
  if(*times && n > 0) {
    audio->chapters_times = malloc(n * sizeof(**times));
    if(audio->chapters_times)
      memcpy(audio->chapters_times, *times, n * sizeof(**times));
  }
  return n;
}

static int audio_pack_pts(const uint8_t *block, uint32_t *pts) {
  for(int i = 14; i < 2030; i++) {
    if(block[i] != 0x00 || block[i + 1] != 0x00 || block[i + 2] != 0x01 || block[i + 3] != 0xbd)
      continue;
    if(!(block[i + 7] & 0x80))
      return 0;
    *pts = ((uint32_t)(block[i + 9] & 0x0e) << 29) | ((uint32_t)block[i + 10] << 22)
           | ((uint32_t)(block[i + 11] & 0xfe) << 14) | ((uint32_t)block[i + 12] << 7)
           | (block[i + 13] >> 1);
    return 1;
  }
  return 0;
}

void audio_title_note_block(audio_nav_t *audio, const uint8_t *block) {
  const atsi_title_record_t *record = audio_title_record(audio);
  uint32_t pts;

  if(!record || !record->atsi_track_timestamp_rows || audio->program < 1
     || audio->program > record->nr_tracks || !audio_pack_pts(block, &pts))
    return;

  /* the first packet time is the low 32 bits of its PTS */
  audio->pts_real = pts - record->atsi_track_timestamp_rows[audio->program - 1].first_pts_of_track;
  audio->pts_valid = 1;
}
