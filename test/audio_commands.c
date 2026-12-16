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

/* this test covers the menu commands of the audio zone rewritten into codes the video evaluator takes */
/* it builds its own disc tables and needs no disc */

#include <stdio.h>
#include <string.h>

#include <dvdread/ifo_types.h>
#include <dvdread/nav_types.h>

#include "audio/audio_nav.h"

#include "check.h"

static vm_cmd_t cmd(uint8_t a, uint8_t b, uint8_t c, uint8_t d,
                    uint8_t e, uint8_t f, uint8_t g, uint8_t h) {
  vm_cmd_t out;

  out.bytes[0] = a; out.bytes[1] = b; out.bytes[2] = c; out.bytes[3] = d;
  out.bytes[4] = e; out.bytes[5] = f; out.bytes[6] = g; out.bytes[7] = h;
  return out;
}

int main(void) {
  vm_cmd_t src, dest;

  src = cmd(0x30, 0x09, 0x00, 0x00, 0x00, 0x03, 0x00, 0x00);
  audio_menu_translate(&dest, &src, 1);
  check((dest.bytes[1] & 0x0f) == 0x02, "jump 9 becomes JumpTT");
  check(dest.bytes[5] == 0x03, "jump 9 keeps its title");

  src = cmd(0x30, 0x0a, 0x00, 0x01, 0x00, 0x04, 0x00, 0x00);
  audio_menu_translate(&dest, &src, 1);
  check((dest.bytes[1] & 0x0f) == 0x05, "jump 10 becomes JumpVTS_PTT");
  check(dest.bytes[3] == 0x04, "jump 10 moves the part into byte 3");
  check((dest.bytes[5] & 0x7f) == 0x01, "jump 10 moves the title into byte 5");

  /* a part wider than its field must not spill into the title */
  src = cmd(0x30, 0x0a, 0x00, 0x01, 0x00, 0xff, 0x00, 0x00);
  audio_menu_translate(&dest, &src, 1);
  check((dest.bytes[5] & 0x7f) == 0x01, "an oversized part leaves the title alone");

  src = cmd(0x30, 0x2b, 0x00, 0x00, 0x00, 0x00, 0x01, 0x02);
  audio_menu_translate(&dest, &src, 1);
  check(dest.bytes[0] == 0x20 && dest.bytes[7] == 0x10, "jump 11 becomes LinkRSM");
  check(dest.bytes[3] == 0x01 && dest.bytes[5] == 0x02, "the resume keeps its compare");

  src = cmd(0x20, 0x02, 0x00, 0x00, 0x00, 0x00, 0x00, 0x07);
  audio_menu_translate(&dest, &src, 1);
  check((dest.bytes[1] & 0x0f) == 0x06, "link 2 becomes LinkPGN");
  src = cmd(0x20, 0x03, 0x00, 0x00, 0x00, 0x00, 0x00, 0x07);
  audio_menu_translate(&dest, &src, 1);
  check((dest.bytes[1] & 0x0f) == 0x06, "link 3 becomes LinkPGN");
  check(dest.bytes[7] == 0x07, "a still link keeps its program number");

  src = cmd(0x20, 0x01, 0x00, 0x00, 0x00, 0x00, 0x00, 0x12);
  audio_menu_translate(&dest, &src, 1);
  check((dest.bytes[7] & 0x1f) == 0x02, "link 0x12 becomes LinkNextC");
  src = cmd(0x20, 0x01, 0x00, 0x00, 0x00, 0x00, 0x00, 0x13);
  audio_menu_translate(&dest, &src, 1);
  check((dest.bytes[7] & 0x1f) == 0x03, "link 0x13 becomes LinkPrevC");
  check(dest.bytes[6] == 0x00, "a button link keeps its button number");

  src = cmd(0x71, 0x02, 0x00, 0x03, 0x0c, 0x00, 0x00, 0x0b);
  audio_menu_translate(&dest, &src, 1);
  check((dest.bytes[1] & 0x0f) == 0x06, "a set and link still link becomes LinkPGN");
  check(dest.bytes[0] == 0x71, "the set half is left alone");
  src = cmd(0x71, 0x02, 0x00, 0x07, 0x00, 0x00, 0x00, 0x09);
  audio_menu_translate(&dest, &src, 1);
  check((dest.bytes[1] & 0x0f) == 0x01, "a still set-and-link 9 becomes LinkSIns");
  check(dest.bytes[7] == 0x09, "that LinkSIns is TopPGC");
  src = cmd(0x71, 0x01, 0x00, 0x00, 0x00, 0x00, 0x00, 0x12);
  audio_menu_translate(&dest, &src, 1);
  check((dest.bytes[7] & 0x1f) == 0x02, "a set and link button link loses the zone bit");

  /* link 3 counts stills so the flag has to survive the translation */
  {
    audio_nav_t audio;
    link_t link;
    vm_cmd_t one;

    memset(&audio, 0, sizeof(audio));
    one = cmd(0x20, 0x03, 0x00, 0x00, 0x00, 0x00, 0x04, 0x02);
    audio_menu_eval(&audio, &one, 1, &link);
    check(audio.link_still == 1, "link 3 marks the link as counting stills");

    one = cmd(0x20, 0x02, 0x00, 0x00, 0x00, 0x00, 0x04, 0x02);
    audio_menu_eval(&audio, &one, 1, &link);
    check(audio.link_still == 0, "link 2 leaves it counting programs");

    one = cmd(0x71, 0x03, 0x00, 0x00, 0x00, 0x00, 0x04, 0x02);
    audio_menu_eval(&audio, &one, 1, &link);
    check(audio.link_still == 1, "a set and link carries the same meaning");

    one = cmd(0x20, 0x01, 0x00, 0x00, 0x00, 0x00, 0x00, 0x12);
    audio_menu_eval(&audio, &one, 1, &link);
    check(audio.link_dlist == 1, "0x12 is next still");
    check(audio.link_still == 0, "0x12 does not count stills by number");
    check(link.command == LinkNextC, "0x12 still evals as NextC for the machine");

    one = cmd(0x20, 0x01, 0x00, 0x00, 0x00, 0x00, 0x00, 0x13);
    audio_menu_eval(&audio, &one, 1, &link);
    check(audio.link_dlist == -1, "0x13 is previous still");

    one = cmd(0x20, 0x01, 0x00, 0x00, 0x00, 0x00, 0x00, 0x11);
    audio_menu_eval(&audio, &one, 1, &link);
    check(audio.link_dlist == 2, "0x11 is the first still");

    one = cmd(0x20, 0x01, 0x00, 0x00, 0x00, 0x00, 0x00, 0x02);
    audio_menu_eval(&audio, &one, 1, &link);
    check(audio.link_dlist == 0, "album 0x02 is not a still step");

    one = cmd(0x20, 0x02, 0x00, 0x00, 0x00, 0x00, 0x04, 0x04);
    audio_menu_eval(&audio, &one, 1, &link);
    check(audio.link_dlist == 0, "a program link is not a still step");
    check(audio.link_still == 0, "selector 2 counts programs");

    one = cmd(0x71, 0x01, 0x00, 0x00, 0x00, 0x00, 0x00, 0x12);
    audio_menu_eval(&audio, &one, 1, &link);
    check(audio.link_dlist == 1, "a set and link 0x12 is still next");

    one = cmd(0x71, 0x01, 0x00, 0x0b, 0x04, 0x00, 0x04, 0x0d);
    audio_menu_eval(&audio, &one, 1, &link);
    check(link.command == LinkTailPGC, "selector 1 + 0x0d is LinkTailPGC");
    check(audio.link_still == 0, "TailPGC is not a still index");
    check(audio.registers.GPRM[11] == 0x0400, "the set half writes GPRM 11");

    one = cmd(0x71, 0x04, 0x00, 0x0b, 0x1c, 0x00, 0x00, 0x0e);
    audio_menu_eval(&audio, &one, 1, &link);
    check(link.command == LinkPGCN, "selector 4 + 0x0e is LinkPGCN");
    check(link.data1 == 14, "the 0x0e byte is PGCN 14");

    one = cmd(0x71, 0x02, 0x00, 0x03, 0x2c, 0x00, 0x00, 0x0b);
    audio_menu_eval(&audio, &one, 1, &link);
    check(link.command == LinkPGN, "selector 2 + 0x0b is a program number");
    check(link.data1 == 11, "that program is 11");
    check(audio.link_still == 0, "selector 2 does not count stills");
    check(audio.registers.GPRM[3] == 0x2c00, "the set half writes GPRM 3, not SPRM");

    /* on a still overlay the link code 9 in set and link means TopPGC */
    /* it does not mean program 9 */
    one = cmd(0x71, 0x02, 0x00, 0x07, 0x00, 0x00, 0x00, 0x09);
    audio_menu_eval(&audio, &one, 1, &link);
    check(link.command == LinkTopPGC, "still home is LinkTopPGC");
    check(audio.registers.GPRM[7] == 0, "still home clears GPRM 7");

    memset(&audio, 0, sizeof(audio));
    audio.registers.SPRM[23] = 1;
    audio.registers.GPRM[4] = 1;
    one = cmd(0x61, 0x02, 0x00, 0x07, 0x00, 0x97, 0x00, 0x09);
    audio_menu_eval(&audio, &one, 1, &link);
    check(link.command == LinkTopPGC, "still playlist is LinkTopPGC");
    check(audio.registers.GPRM[7] == 1, "still playlist copies SPRM 23 into GPRM 7");
    check(audio.registers.GPRM[4] == 1, "still playlist leaves GPRM 4 alone");

    one = cmd(0x20, 0x02, 0x00, 0x00, 0x00, 0x00, 0x00, 0x09);
    audio_menu_eval(&audio, &one, 1, &link);
    check(link.command == LinkPGN, "a plain still 9 is still a program");
    check(link.data1 == 9, "that program is 9");

    one = cmd(0x71, 0x02, 0x00, 0x05, 0x00, 0x00, 0x00, 0x0d);
    audio_menu_eval(&audio, &one, 1, &link);
    check(link.command == LinkPGN, "selector 2 + 0x0d is a program number");
    check(link.data1 == 13, "that program is 13");
    check(audio.link_still == 0, "selector 2 does not count stills");

    one = cmd(0x20, 0x03, 0x00, 0x00, 0x00, 0x00, 0x00, 0x0c);
    audio_menu_eval(&audio, &one, 1, &link);
    check(audio.link_still == 1, "selector 3 + 12 counts stills");
    check(link.data1 == 12, "the still number is 12");
  }

  {
    audio_nav_t audio;
    link_t link;
    vm_cmd_t pre[4];

    memset(&audio, 0, sizeof(audio));
    pre[0] = cmd(0x71, 0x00, 0x00, 0x00, 0x00, 0x01, 0x00, 0x00);
    pre[1] = cmd(0x20, 0xa4, 0x00, 0x01, 0x00, 0x01, 0x00, 0x03);
    pre[2] = cmd(0x20, 0xa4, 0x00, 0x01, 0x00, 0x02, 0x00, 0x04);
    pre[3] = cmd(0x71, 0x00, 0x00, 0x01, 0x00, 0x01, 0x00, 0x00);

    check(audio_menu_eval(&audio, pre, 4, &link) == 0,
          "first visit to 0x82 does not link");
    check(audio.registers.GPRM[1] == 1, "first visit sets GPRM 1");

    check(audio_menu_eval(&audio, pre, 4, &link) != 0,
          "second visit to 0x82 links");
    check(link.command == LinkPGCN, "that link is LinkPGCN");
    check(link.data1 == 3, "the splash is PGC 3");
  }

  {
    audio_nav_t audio;
    link_t link;
    vm_cmd_t pre[8];

    pre[0] = cmd(0x71, 0x00, 0x00, 0x05, 0x00, 0x01, 0x00, 0x00);
    pre[1] = cmd(0x56, 0x20, 0x00, 0x00, 0x04, 0x00, 0x04, 0x05);
    pre[2] = cmd(0x71, 0x00, 0x00, 0x05, 0x00, 0x02, 0x00, 0x00);
    pre[3] = cmd(0x56, 0x20, 0x00, 0x00, 0x08, 0x00, 0x04, 0x05);
    pre[4] = cmd(0x71, 0xa0, 0x07, 0x04, 0x00, 0x00, 0x00, 0x00);
    pre[5] = cmd(0x20, 0xa4, 0x00, 0x04, 0x00, 0x01, 0x00, 0x05);
    pre[6] = cmd(0x20, 0xa4, 0x00, 0x04, 0x00, 0x02, 0x00, 0x06);
    pre[7] = cmd(0x20, 0xd4, 0x00, 0x09, 0x00, 0x00, 0x00, 0x2b);

    memset(&audio, 0, sizeof(audio));
    audio.registers.GPRM[4] = 1;
    audio.registers.GPRM[7] = 0;
    check(audio_menu_eval(&audio, pre, 8, &link) == 0,
          "cleared GPRM 7 stays on the album page");
    check(audio.registers.GPRM[4] == 0, "cleared GPRM 7 forgets the playlist");

    memset(&audio, 0, sizeof(audio));
    audio.registers.GPRM[4] = 1;
    audio.registers.GPRM[7] = 1;
    check(audio_menu_eval(&audio, pre, 8, &link) != 0,
          "a set GPRM 7 returns to the playlist");
    check(link.command == LinkPGCN, "that return is LinkPGCN");
    check(link.data1 == 5, "title 1's playlist is PGC 5");

    memset(&audio, 0, sizeof(audio));
    audio.registers.GPRM[4] = 2;
    audio.registers.GPRM[7] = 2;
    audio_menu_eval(&audio, pre, 8, &link);
    check(link.data1 == 6, "title 2's playlist is PGC 6");
  }

  /* LinkRSM sits at the edge of the video codes and stays one */
  src = cmd(0x20, 0x01, 0x00, 0x00, 0x00, 0x00, 0x00, 0x10);
  audio_menu_translate(&dest, &src, 1);
  check(dest.bytes[7] == 0x10, "LinkRSM is left alone");

  src = cmd(0x30, 0x02, 0x00, 0x00, 0x00, 0x05, 0x00, 0x00);
  audio_menu_translate(&dest, &src, 1);
  check(memcmp(&dest, &src, sizeof(src)) == 0, "a video opcode is untouched");

  /* the translator writes into a fixed array */
  /* a longer run must be refused */
  {
    audio_nav_t audio;
    static vm_cmd_t many[512];
    link_t link;

    memset(&audio, 0, sizeof(audio));
    check(audio_menu_eval(&audio, many, 512, &link) == 0,
          "an overlong command run is refused");
    check(audio_menu_eval(&audio, many, 0, &link) == 0,
          "an empty command run is refused");
    check(audio_menu_eval(&audio, NULL, 1, &link) == 0,
          "a null command run is refused");
  }

  {
    audio_nav_t audio;
    link_t link;
    vm_cmd_t one;

    memset(&audio, 0, sizeof(audio));
    one = cmd(0x51, 0x06, 0x00, 0x00, 0xc0, 0x00, 0x00, 0x02);
    check(audio_menu_eval(&audio, &one, 1, &link) != 0,
          "SetSTN with a link evals");
    check(audio.registers.SPRM[2] == 0x40, "SetSTN 0xc0 is stream 0 shown");
    check(link.command == LinkPGN, "the link half is LinkPGN");
    check(link.data1 == 2, "that program is 2");

    one = cmd(0x51, 0x06, 0x00, 0x00, 0xc5, 0x00, 0x00, 0x02);
    audio_menu_eval(&audio, &one, 1, &link);
    check(audio.registers.SPRM[2] == 0x45, "SetSTN 0xc5 is stream 5 shown");

    one = cmd(0x51, 0x06, 0x00, 0x00, 0x80, 0x00, 0x00, 0x02);
    audio_menu_eval(&audio, &one, 1, &link);
    check(audio.registers.SPRM[2] == 0, "SetSTN 0x80 turns subtitles off");
  }

  {
    audio_nav_t looped;
    uint32_t sector = 0;

    memset(&looped, 0, sizeof(looped));
    looped.link_pending = 1;
    looped.spins = 1000;
    check(audio_menu_step(&looped, &sector) == AUDIO_STEP_ERROR,
          "a menu loop past its limit ends in an error and not a retry");
    check(!looped.link_pending, "that loop does not keep its queued link");
  }

  printf(fails ? "%d failure(s)\n" : "ok\n", fails);
  return fails != 0;
}
