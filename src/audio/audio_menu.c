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
#include <dvdread/ifo_types.h>
#include <dvdread/nav_read.h>

#include "audio_nav.h"
#include "vm/vm.h"
#include "vm/getset.h"
#include "vm/play.h"

#define AMGM_ENTRY_TOP 0x82

/* a go up page of 0xFFFF means the same as resume */
#define AMGM_GOUP_RESUME 0xffff

/* only the first language unit is read */
/* its exists byte is 0x80 when present and 0x00 when not */
static const pgcit_t *audio_menu_pgcit(const audio_nav_t *audio) {
  const pgci_ut_t *ut;

  if(!audio || !audio->amgi)
    return NULL;

  ut = ifo_menu_pgci_ut(audio->amgi);
  if(!ut || ut->nr_of_lus == 0 || !ut->lu)
    return NULL;

  return ut->lu[0].pgcit;
}

int audio_menu_page_count(const audio_nav_t *audio) {
  const pgcit_t *pgcit = audio_menu_pgcit(audio);

  return pgcit ? pgcit->nr_of_pgci_srp : 0;
}

const pgc_t *audio_menu_page(const audio_nav_t *audio, int page) {
  const pgcit_t *pgcit = audio_menu_pgcit(audio);

  if(!pgcit || page < 1 || page > pgcit->nr_of_pgci_srp)
    return NULL;

  return pgcit->pgci_srp[page - 1].pgc;
}

int audio_menu_entry_page(const audio_nav_t *audio) {
  const pgcit_t *pgcit = audio_menu_pgcit(audio);

  if(!pgcit)
    return 0;

  for(int i = 0; i < pgcit->nr_of_pgci_srp; i++)
    if(pgcit->pgci_srp[i].entry_id == AMGM_ENTRY_TOP)
      return i + 1;

  return pgcit->nr_of_pgci_srp ? 1 : 0;
}

static int audio_menu_cell_range(const pgc_t *pgc, int cell,
                          uint32_t *first, uint32_t *last) {
  if(!pgc || !pgc->cell_playback || cell < 1 || cell > pgc->nr_of_cells)
    return 0;

  *first = pgc->cell_playback[cell - 1].first_sector;
  *last = pgc->cell_playback[cell - 1].last_sector;
  return *last >= *first;
}

#define JUMP_INSTRUCTION   0x30
#define JUMP_SUB_MASK      0x0f
#define JUMP_SUB_TITLE     0x09
#define JUMP_SUB_PART      0x0a
#define JUMP_SUB_RSM       0x0b
#define JUMP_SUB_JUMPTT    0x02
#define JUMP_SUB_JUMPPTT   0x05

/* the video decoder drops link codes over 0x10 */
/* so 0x12 and 0x13 arrive as NextC and PrevC */
#define LINK_INSTRUCTION   0x20
#define SET_LINK_MASK      0xe0
#define SET_LINK_INSTRUCTION 0x60
#define LINK_SUB_STILL_A   0x02
#define LINK_SUB_STILL_B   0x03
#define LINK_SUB_BUTTON    0x01
#define LINK_SUB_PROGRAM   0x06
#define LINK_SUB_PGCN      0x04

#define LINK_OP_MASK       0x1f
#define LINK_OP_TOP_PGC    0x09
#define LINK_OP_ZONE       0x10
#define LINK_OP_DLIST_TOP  0x11
#define LINK_OP_DLIST_NEXT 0x12
#define LINK_OP_DLIST_PREV 0x13
#define LINK_OP_RSM        0x10

#define JUMP_RSM_KEEP      0x70

#define STILL_LINK_PREV    (-1)
#define STILL_LINK_NEXT    1
#define STILL_LINK_FIRST   2

#define MENU_COMMANDS_MAX  128

#define MENU_SPINS_MAX     256

static void audio_menu_translate_link(vm_cmd_t *dest, const vm_cmd_t *src) {
  uint8_t sub = src->bytes[1] & JUMP_SUB_MASK;
  uint8_t op = src->bytes[7] & LINK_OP_MASK;

  /* on a still overlay the link code 9 in set and link means TopPGC */
  /* it does not mean program 9 */
  if(sub == LINK_SUB_STILL_A
     && (src->bytes[0] & SET_LINK_MASK) == SET_LINK_INSTRUCTION
     && op == LINK_OP_TOP_PGC)
    dest->bytes[1] = (uint8_t)((src->bytes[1] & ~JUMP_SUB_MASK)
                               | LINK_SUB_BUTTON);
  else if(sub == LINK_SUB_STILL_A || sub == LINK_SUB_STILL_B)
    dest->bytes[1] = (uint8_t)((src->bytes[1] & ~JUMP_SUB_MASK)
                               | LINK_SUB_PROGRAM);
  else if(sub == LINK_SUB_BUTTON && op > LINK_OP_ZONE)
    dest->bytes[7] = (uint8_t)(src->bytes[7] & ~LINK_OP_ZONE);
}

void audio_menu_translate(vm_cmd_t *dest, const vm_cmd_t *src, int nr) {
  for(int i = 0; i < nr; i++) {
    dest[i] = src[i];

    if((src[i].bytes[0] & 0xf0) == LINK_INSTRUCTION
       || (src[i].bytes[0] & SET_LINK_MASK) == SET_LINK_INSTRUCTION) {
      audio_menu_translate_link(&dest[i], &src[i]);
      continue;
    }

    if((src[i].bytes[0] & 0xf0) != JUMP_INSTRUCTION)
      continue;

    switch(src[i].bytes[1] & JUMP_SUB_MASK) {
    case JUMP_SUB_RSM:
      /* a link compares other bytes than a jump so the two registers move */
      dest[i] = (vm_cmd_t){{ LINK_INSTRUCTION,
                             (uint8_t)((src[i].bytes[1] & JUMP_RSM_KEEP) | LINK_SUB_BUTTON),
                             0, src[i].bytes[6], 0, src[i].bytes[7], 0, LINK_OP_RSM }};
      break;
    case JUMP_SUB_TITLE:
      dest[i].bytes[1] = (uint8_t)((src[i].bytes[1] & ~JUMP_SUB_MASK)
                                   | JUMP_SUB_JUMPTT);
      break;
    case JUMP_SUB_PART: {
      uint16_t title = (uint16_t)(((src[i].bytes[2] & 0x03) << 8)
                                  | src[i].bytes[3]);
      uint16_t part = (uint16_t)(src[i].bytes[5] & 0x7f);

      dest[i].bytes[1] = (uint8_t)((src[i].bytes[1] & ~JUMP_SUB_MASK)
                                   | JUMP_SUB_JUMPPTT);
      dest[i].bytes[2] = (uint8_t)((src[i].bytes[2] & ~0x03)
                                   | ((part >> 8) & 0x03));
      dest[i].bytes[3] = (uint8_t)(part & 0xff);
      dest[i].bytes[5] = (uint8_t)((src[i].bytes[5] & 0x80) | (title & 0x7f));
      break;
    }
    default:
      break;
    }
  }
}

static void audio_menu_note_link(audio_nav_t *audio, const vm_cmd_t *cmd) {
  int is_link = (cmd->bytes[0] & 0xf0) == LINK_INSTRUCTION
             || (cmd->bytes[0] & SET_LINK_MASK) == SET_LINK_INSTRUCTION;
  uint8_t sub = cmd->bytes[1] & JUMP_SUB_MASK;
  uint8_t op = cmd->bytes[7] & LINK_OP_MASK;

  if(!is_link)
    return;

  if(sub == LINK_SUB_STILL_B)
    audio->link_still = 1;

  if(sub != LINK_SUB_BUTTON)
    return;

  if(op == LINK_OP_DLIST_NEXT)
    audio->link_dlist = STILL_LINK_NEXT;
  else if(op == LINK_OP_DLIST_PREV)
    audio->link_dlist = STILL_LINK_PREV;
  else if(op == LINK_OP_DLIST_TOP)
    audio->link_dlist = STILL_LINK_FIRST;
}

int audio_menu_eval(audio_nav_t *audio, const vm_cmd_t *cmds, int nr,
                           link_t *link) {
  vm_cmd_t translated[MENU_COMMANDS_MAX];
  int32_t fired = 0;

  memset(link, 0, sizeof(*link));
  if(!cmds || nr <= 0 || nr > MENU_COMMANDS_MAX)
    return 0;

  audio->link_still = 0;
  audio->link_dlist = 0;

  audio_menu_translate(translated, cmds, nr);
  if(vmEval_CMD_fired(translated, nr, &audio->registers, link, &fired) == 0)
    return 0;

  audio_menu_note_link(audio, &cmds[fired]);
  return 1;
}

static int audio_menu_enter_cell(audio_nav_t *audio, const pgc_t *pgc,
                                 int cell) {
  uint32_t first, last;

  if(!audio_menu_cell_range(pgc, cell, &first, &last))
    return 0;

  audio->cell = cell;
  audio->block = first;
  audio->cell_last = last;
  audio->still_seconds = 0;
  audio->still_offered = 0;
  return 1;
}

static audio_step_t audio_menu_queue_link(audio_nav_t *audio, const link_t *link) {
  audio->link = *link;
  audio->link_pending = 1;
  return AUDIO_STEP_AGAIN;
}


#define TAKEN_STOP  1
#define TAKEN_ERROR 2
#define TAKEN_LEAVE 3

static void audio_menu_enter_page(audio_nav_t *audio, int page) {
  if(page != audio->page || audio->source != DVDNAV_DVDA_SOURCE_MENU) {
    audio->button = 0;
    audio->hop_pending = 1;
    audio->palette_pending = 1;
    audio->hl_pending = 1;
  }
  audio->page = page;
}

static int audio_menu_take(audio_nav_t *audio, int kind, const link_t *link) {
  audio->taken = kind;
  audio->link = *link;
  return 1;
}

static int audio_menu_filter(void *owner, link_t *link) {
  audio_nav_t *audio = owner;
  vm_t *vm = audio->vm;
  const pgc_t *pgc = vm->state.pgc;

  if(++audio->spins > MENU_SPINS_MAX)
    return audio_menu_take(audio, TAKEN_ERROR, link);

  switch(link->command) {
  case LinkPrevC:
    if(vm->state.cellN <= 1)
      link->command = LinkTailPGC;
    return 0;
  case LinkPrevPG:
    if(vm->state.pgN <= 1)
      link->command = LinkTailPGC;
    return 0;
  case LinkPGN:
  case LinkCN:
    if(link->data1 < 1)
      link->command = LinkTailPGC;
    return 0;
  case LinkPGCN:
    return link->data1 >= 1 && link->data1 <= audio_menu_page_count(audio) ? 0
                                                                           : audio_menu_take(audio, TAKEN_STOP, link);
  case LinkNextPGC:
    return pgc->next_pgc_nr ? 0 : audio_menu_take(audio, TAKEN_STOP, link);
  case LinkPrevPGC:
    return pgc->prev_pgc_nr ? 0 : audio_menu_take(audio, TAKEN_STOP, link);
  case LinkGoUpPGC:
    if(pgc->goup_pgc_nr == AMGM_GOUP_RESUME)
      return audio_menu_take(audio, TAKEN_LEAVE, link);
    return pgc->goup_pgc_nr ? 0 : audio_menu_take(audio, TAKEN_STOP, link);
  case LinkNoLink:
  case LinkTopC:
  case LinkNextC:
  case LinkTopPG:
  case LinkNextPG:
  case LinkTopPGC:
  case LinkTailPGC:
    return 0;
  default:
    return audio_menu_take(audio, TAKEN_LEAVE, link);
  }
}

static vm_t *audio_menu_seat(audio_nav_t *audio) {
  const pgci_ut_t *ut = ifo_menu_pgci_ut(audio->amgi);
  vm_t *vm = audio->vm;

  if(!vm) {
    vm = vm_new_vm(audio->priv, &audio->logcb);
    if(!vm)
      return NULL;
    vm->state.domain = DVD_DOMAIN_VMGM;
    vm->link_filter = audio_menu_filter;
    vm->owner = audio;
    audio->vm = vm;

    for(int page = 1; page <= audio_menu_page_count(audio); page++) {
      const pgc_command_tbl_t *tbl = audio_menu_page(audio, page)->command_tbl;

      if(!tbl)
        continue;
      audio_menu_translate(tbl->pre_cmds, tbl->pre_cmds, tbl->nr_of_pre);
      audio_menu_translate(tbl->post_cmds, tbl->post_cmds, tbl->nr_of_post);
      audio_menu_translate(tbl->cell_cmds, tbl->cell_cmds, tbl->nr_of_cell);
    }
  }

  vm->vmgi = audio->amgi;
  vm->state.registers = audio->registers;
  if(ut && ut->nr_of_lus)
    vm->state.registers.SPRM[0] = ut->lu[0].lang_code;

  if(audio->page >= 1 && set_PGCN(vm, audio->page)) {
    vm->state.cellN = audio->cell;
    set_PGN(vm);
  }
  return vm;
}

static audio_step_t audio_menu_leave(audio_nav_t *audio, const link_t *link) {
  switch(link->command) {
  case LinkRSM:
  case LinkGoUpPGC:
    return audio_nav_resume(audio) ? AUDIO_STEP_AGAIN : AUDIO_STEP_ERROR;
  case JumpTT:
  case JumpVTS_TT:
    return audio_title_call(audio, link->data1, 1);
  case JumpVTS_PTT:
    return audio_title_call(audio, link->data1, link->data2);
  case JumpSS_VMGM_PGC:
  case CallSS_VMGM_PGC:
    return audio_menu_open_page(audio, link->data1);
  case JumpSS_FP:
  case CallSS_FP:
  case JumpSS_VMGM_MENU:
  case CallSS_VMGM_MENU:
  case JumpSS_VTSM:
  case CallSS_VTSM:
    return audio_menu_open_page(audio, audio_menu_entry_page(audio));
  default:
    return AUDIO_STEP_STOP;
  }
}

static audio_step_t audio_menu_run(audio_nav_t *audio, link_t link) {
  vm_t *vm = audio->vm;
  uint16_t button;
  int played;

  button = vm->state.registers.SPRM[8];
  audio->taken = 0;
  played = vm_exec_link(vm, link);

  audio->registers = vm->state.registers;
  if(vm->state.pgcN >= 1 && audio->taken != TAKEN_ERROR)
    audio_menu_enter_page(audio, vm->state.pgcN);
  if(vm->state.registers.SPRM[8] != button)
    audio_menu_select(audio, vm->state.registers.SPRM[8] >> 10);

  switch(audio->taken) {
  case TAKEN_ERROR:
    return AUDIO_STEP_ERROR;
  case TAKEN_STOP:
    return AUDIO_STEP_STOP;
  case TAKEN_LEAVE:
    return audio_menu_leave(audio, &audio->link);
  }

  if(played && !audio_menu_enter_cell(audio, vm->state.pgc, vm->state.cellN))
    return audio_menu_run(audio, (link_t){ LinkTailPGC, 0, 0, 0 });

  return AUDIO_STEP_AGAIN;
}

static audio_step_t audio_menu_settle(audio_nav_t *audio, audio_step_t step) {
  if((step == AUDIO_STEP_ERROR || step == AUDIO_STEP_STOP)
     && audio->spins <= MENU_SPINS_MAX && audio_menu_entry_page(audio) >= 1)
    return audio_menu_open_page(audio, audio_menu_entry_page(audio));

  return step;
}

static audio_step_t audio_menu_go(audio_nav_t *audio, link_t link) {
  return audio_menu_seat(audio) ? audio_menu_run(audio, link) : AUDIO_STEP_ERROR;
}

audio_step_t audio_menu_open_page(audio_nav_t *audio, int page) {
  if(!audio_menu_page(audio, page))
    return AUDIO_STEP_ERROR;

  audio_menu_enter_page(audio, page);
  audio->cell = 0;
  audio->block = 1;
  audio->cell_last = 0;
  audio->still_seconds = 0;
  audio->still_count = 0;

  if(audio->source != DVDNAV_DVDA_SOURCE_MENU) {
    audio_title_close(audio);
    audio->source = DVDNAV_DVDA_SOURCE_MENU;
    audio->interactive = 1;
    audio->state_sent = 0;
  }

  if(!audio_menu_seat(audio))
    return AUDIO_STEP_ERROR;

  return audio_menu_settle(audio, audio_menu_run(audio, play_PGC(audio->vm)));
}

static int audio_menu_album_page(const audio_nav_t *audio) {
  int entry = audio_menu_entry_page(audio);
  int n = audio_menu_page_count(audio);

  for(int page = 1; page <= n; page++) {
    const pgc_t *pgc = audio_menu_page(audio, page);
    const vm_cmd_t *post;
    int dest;

    if(page == entry || !pgc || !pgc->cell_playback || pgc->nr_of_cells < 1)
      continue;
    if(pgc->cell_playback[0].still_time < 1
       || pgc->cell_playback[0].still_time > 5)
      continue;
    if(!pgc->command_tbl || pgc->command_tbl->nr_of_post < 1
       || !pgc->command_tbl->post_cmds)
      continue;

    post = &pgc->command_tbl->post_cmds[pgc->command_tbl->nr_of_post - 1];
    if((post->bytes[0] & 0xf0) != LINK_INSTRUCTION
       || (post->bytes[1] & JUMP_SUB_MASK) != LINK_SUB_PGCN)
      continue;

    dest = ((post->bytes[6] & 0x7f) << 8) | post->bytes[7];
    if(dest >= 1 && dest <= n)
      return dest;
  }

  if(audio->page >= 1 && audio->page <= n)
    return audio->page;
  return entry;
}

static int audio_menu_link_button(const link_t *link) {
  switch(link->command) {
  case LinkPTTN:
  case LinkPGN:
  case LinkCN:
    return link->data2;
  case LinkNoLink:
  case LinkTopC:
  case LinkNextC:
  case LinkPrevC:
  case LinkTopPG:
  case LinkNextPG:
  case LinkPrevPG:
  case LinkTopPGC:
  case LinkNextPGC:
  case LinkPrevPGC:
  case LinkGoUpPGC:
  case LinkTailPGC:
  case LinkRSM:
    return link->data1;
  default:
    return 0;
  }
}

static int audio_menu_follow_title(audio_nav_t *audio, const link_t *link,
                                   audio_step_t *step) {
  int parts = audio_nav_part_count(audio, audio->title);
  int titles = audio_nav_title_count(audio);
  int program = audio->program;
  int title = audio->title;

  *step = AUDIO_STEP_AGAIN;

  switch((int)link->command) {
  case LinkTopC:
    *step = audio_title_move_cell(audio, 0) ? AUDIO_STEP_AGAIN : AUDIO_STEP_ERROR;
    return 1;
  case LinkNextC:
    *step = audio_title_move_cell(audio, 1) ? AUDIO_STEP_AGAIN : AUDIO_STEP_ERROR;
    return 1;
  case LinkPrevC:
    *step = audio_title_move_cell(audio, -1) ? AUDIO_STEP_AGAIN : AUDIO_STEP_ERROR;
    return 1;

  case LinkTopPG:
    *step = audio_title_play(audio, title, program);
    return 1;
  case LinkNextPG:
    *step = audio_title_play(audio, title, program < parts ? program + 1 : parts);
    return 1;
  case LinkPrevPG:
    *step = audio_title_play(audio, title, program > 1 ? program - 1 : 1);
    return 1;

  case LinkPGN: {
    int to_title, to_program;

    if(audio->link_still && audio->still_count > 0)
      *step = audio_still_show(audio, link->data1) ? AUDIO_STEP_AGAIN
                                                   : AUDIO_STEP_ERROR;
    else if(audio_nav_locate_track(audio, title, link->data1, &to_title, &to_program))
      *step = audio_title_play(audio, to_title, to_program);
    else
      *step = audio_title_play(audio, title, link->data1);
    return 1;
  }
  case LinkTopPGC:
    *step = audio_menu_open_page(audio, audio_menu_album_page(audio));
    return 1;
  case LinkNextPGC:
    *step = title < 1 ? AUDIO_STEP_ERROR
          : audio_title_play(audio, title < titles ? title + 1 : titles, 1);
    return 1;
  case LinkPrevPGC:
    *step = title < 1 ? AUDIO_STEP_ERROR
          : audio_title_play(audio, title > 1 ? title - 1 : 1, 1);
    return 1;
  default:
    return 0;
  }
}

static audio_step_t audio_menu_follow(audio_nav_t *audio, const link_t *link) {
  audio_step_t step;
  int button = audio_menu_link_button(link);
  int still_link = audio->link_dlist;

  audio->link_dlist = 0;
  if(still_link && audio->source != DVDNAV_DVDA_SOURCE_MENU
     && audio->still_count > 0 && audio->stills
     && audio_still_link_move(audio, still_link == STILL_LINK_FIRST ? 0 : still_link))
    return AUDIO_STEP_AGAIN;

  if(button > 0)
    audio_menu_select(audio, button);

  if(audio->source != DVDNAV_DVDA_SOURCE_MENU
     && audio_menu_follow_title(audio, link, &step))
    return step;

  return audio_menu_go(audio, *link);
}

audio_step_t audio_menu_step(audio_nav_t *audio, uint32_t *sector) {
  const pgc_t *pgc;

  if(!audio)
    return AUDIO_STEP_ERROR;

  if(audio->link_pending) {
    link_t link = audio->link;

    audio->link_pending = 0;
    if(++audio->spins > MENU_SPINS_MAX)
      return AUDIO_STEP_ERROR;

    return audio_menu_settle(audio, audio_menu_follow(audio, &link));
  }

  if(audio->block <= audio->cell_last) {
    audio->spins = 0;
    *sector = audio->block++;
    return AUDIO_STEP_BLOCK;
  }

  pgc = audio_menu_page(audio, audio->page);
  if(!pgc)
    return AUDIO_STEP_ERROR;

  /* a still time of 0xFF holds the page */
  /* it waits for the listener to press a button */
  if(audio->still_seconds) {
    audio->spins = 0;
    return AUDIO_STEP_STILL;
  }

  if(!audio->still_offered && audio->cell >= 1 && audio->cell <= pgc->nr_of_cells) {
    audio->still_offered = 1;
    audio->still_seconds = pgc->cell_playback[audio->cell - 1].still_time;
    if(!audio->still_seconds && audio->cell == pgc->nr_of_cells)
      audio->still_seconds = pgc->still_time;
    if(audio->still_seconds)
      return AUDIO_STEP_AGAIN;
  }

  if(++audio->spins > MENU_SPINS_MAX)
    return AUDIO_STEP_ERROR;

  return audio_menu_settle(audio, audio_menu_go(audio, (link_t){ audio->cell < pgc->nr_of_cells ? LinkNextC
                                                                                         : LinkTailPGC, 0, 0, 0 }));
}

void audio_menu_start_button(audio_nav_t *audio, const pci_t *pci) {
  int button;

  if(!audio || !pci->hli.hl_gi.hli_ss || pci->hli.hl_gi.btn_ns == 0)
    return;

  if(audio->button >= 1 && audio->button <= pci->hli.hl_gi.btn_ns)
    return;

  button = pci->hli.hl_gi.fosl_btnn;
  if(button < 1 && audio->page_button && audio->page >= 1)
    button = audio->page_button[audio->page - 1];
  if(button < 1)
    button = 1;
  if(button > pci->hli.hl_gi.btn_ns)
    button = pci->hli.hl_gi.btn_ns;

  audio->button = button;
  audio->registers.SPRM[8] = (uint16_t)(button << 10);
}

/* PrevPG_Search and NextPG_Search step one program inside the menu PGC
   the first program goes to the previous PGC and the last to the next one
   the operation is ignored where that PGC does not exist */
int audio_menu_go_up(audio_nav_t *audio) {
  if(!audio || audio->source != DVDNAV_DVDA_SOURCE_MENU || !audio_menu_page(audio, audio->page))
    return 0;

  return audio_menu_go(audio, (link_t){ LinkGoUpPGC, 0, 0, 0 }) == AUDIO_STEP_AGAIN;
}

int audio_menu_move_page(audio_nav_t *audio, int step) {
  const pgc_t *pgc;
  int program;
  int page;

  if(!audio)
    return 0;

  if(!step)
    return audio_menu_open_page(audio, audio_menu_entry_page(audio)) != AUDIO_STEP_ERROR;

  pgc = audio_menu_page(audio, audio->page);
  if(!pgc)
    return 0;

  if(!audio_menu_seat(audio))
    return 0;

  program = (audio->vm->state.pgN > 0 ? audio->vm->state.pgN : 1) + step;
  if(pgc->program_map && program >= 1 && program <= pgc->nr_of_programs)
    return audio_menu_enter_cell(audio, pgc, pgc->program_map[program - 1]);

  page = step < 0 ? pgc->prev_pgc_nr : pgc->next_pgc_nr;
  if(page < 1 || page > audio_menu_page_count(audio))
    return 0;

  return audio_menu_open_page(audio, page) != AUDIO_STEP_ERROR;
}

void audio_menu_select(audio_nav_t *audio, int button) {
  if(!audio)
    return;

  audio->button = button;
  audio->registers.SPRM[8] = (uint16_t)(button << 10);
  if(audio->page_button && audio->page >= 1
     && audio->page <= audio_menu_page_count(audio))
    audio->page_button[audio->page - 1] = button;
}

int audio_menu_accepts_buttons(const audio_nav_t *audio) {
  return audio && !audio->link_pending;
}

int audio_menu_activate(audio_nav_t *audio, const pci_t *pci) {
  link_t link;

  if(!audio || audio->link_pending || audio->button < 1
     || audio->button > pci->hli.hl_gi.btn_ns)
    return 0;

  if(audio_menu_eval(audio, &pci->hli.btnit[audio->button - 1].cmd, 1, &link))
    audio_menu_queue_link(audio, &link);

  return 1;
}
