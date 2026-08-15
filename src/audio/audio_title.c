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

  switch(mat->asvu_atr[unit->asvu_atrn] & 0xff) {
  case 0x03: return 1;
  case 0x05: return 2;
  default:   return 0;
  }
}

static int audio_still_open(audio_nav_t *audio, int index) {
  const atsi_title_record_t *record = audio_title_record(audio);
  const ats_pg_asv_pbi_srp_t *program = audio_still_program(audio);
  const asvs_mat_t *mat = audio_still_mat(audio);
  const asv_dlist_t *entry;
  const asvu_gi_t *unit;
  uint32_t next;
  int still;

  if(!record || !program || !mat || index < 0 || index >= audio->still_count)
    return 0;
  if(program->asvu_n < 1 || program->asvu_n > mat->asvs_nr_of_asvus)
    return 0;

  entry = &record->dlist[audio->still_first + index];
  unit = &mat->asvu_gi[program->asvu_n - 1];
  still = unit->first_abs_asvn + entry->asv_number - 1;

  if(!audio_still_sector_of(mat, still, &audio->still_block))
    return 0;
  if(audio_still_sector_of(mat, still + 1, &next) && next > audio->still_block)
    audio->still_last = next - 1;
  else
    audio->still_last = mat->asv_ea;

  if(audio->still_last < audio->still_block)
    return 0;

  audio->still_index = index;
  audio->button = entry->fosl_btnn;
  audio->registers.SPRM[8] = (uint16_t)(audio->button << 10);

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
  if(!program || program->dmod.order != 0)
    goto fail;
  audio->still_browsed = program->dmod.timing != 0;

  if(!audio->stills) {
    audio->stills = DVDOpenFile(audio->dvd, 1, DVD_READ_MENU_VOBS);
    if(!audio->stills)
      goto fail;
  }

  if(!audio_still_open(audio, 0))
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

  index = step ? audio->still_index + step : 0;
  if(step && !audio->still_browsed)
    return 0;
  if(step > 0 && index >= audio->still_count)
    index = 0;
  if(index < 0 || index >= audio->still_count)
    return 0;

  return audio_still_open(audio, index);
}

audio_step_t audio_still_step(audio_nav_t *audio, uint32_t *sector) {
  if(!audio || !audio->stills)
    return AUDIO_STEP_ERROR;

  if(audio->still_block <= audio->still_last) {
    *sector = audio->still_block++;
    return AUDIO_STEP_BLOCK;
  }

  audio->source = DVDNAV_DVDA_SOURCE_AUDIO;
  audio->interactive = 0;
  audio->button = 0;
  audio->state_sent = 0;
  return AUDIO_STEP_AGAIN;
}

static int audio_title_enter_cell(audio_nav_t *audio, int cell) {
  const atsi_title_record_t *record = audio_title_record(audio);

  if(!record || !record->atsi_track_pointer_rows
     || cell < 1 || cell > record->nr_pointer_records)
    return 0;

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
  audio->ats = 0;
  audio->record = 0;
  audio->still_count = 0;
}

audio_step_t audio_title_play(audio_nav_t *audio, int title, int part) {
  const track_info_t *row = audio_nav_title(audio, title);
  const atsi_title_record_t *record;

  if(!row)
    return AUDIO_STEP_ERROR;

  if(!audio_nav_title_is_audio(row))
    return AUDIO_STEP_STOP;

  audio_title_close(audio);

  audio->atsi = ifoOpen(audio->dvd, row->group_property);
  if(!audio->atsi || audio->atsi->ifo_format != IFO_AUDIO
     || !audio->atsi->atsi_title_table)
    goto fail;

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
  audio->still_seconds = 0;
  audio->link_pending = 0;
  audio->spins = 0;
  if(audio->source != DVDNAV_DVDA_SOURCE_STILL) {
    audio->source = DVDNAV_DVDA_SOURCE_AUDIO;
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

audio_step_t audio_title_step(audio_nav_t *audio, uint32_t *sector) {
  if(!audio || !audio->aob)
    return AUDIO_STEP_ERROR;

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
