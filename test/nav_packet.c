/*
 * Copyright (C) 2026 VideoLAN
 *
 * This file is part of libdvdnav, a DVD navigation library.
 *
 * libdvdnav is free software; you can redistribute it and/or modify
 * it under the terms of the GNU Lesser General Public License as published
 * by the Free Software Foundation; either version 2.1 of the License, or
 * (at your option) any later version.
 *
 * libdvdnav is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU Lesser General Public License for more details.
 *
 * You should have received a copy of the GNU Lesser General Public License
 * along with libdvdnav; if not, write to the Free Software
 * Foundation, Inc., 51 Franklin Street, Fifth Floor, Boston, MA  02110-1301  USA
 */

/* The lengths in a NAV packet must not lead outside of its block */

#include <pthread.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "dvdnav/dvdnav.h"
#include "vm/decoder.h"
#include "vm/vm.h"
#include "dvdnav_internal.h"

#include "check.h"

#define PACK_LEN    14
#define SYSTEM_LEN  18
#define PCI_LBN     0x01020304
#define DSI_LBN     0x05060708

static dvdnav_t nav;
static pci_t pci;
static dsi_t dsi;

static void put_header(uint8_t *p, uint8_t id, unsigned len) {
  p[2] = 1;
  p[3] = id;
  p[4] = (uint8_t)(len >> 8);
  p[5] = (uint8_t)len;
}

static void put_lbn(uint8_t *p, uint32_t lbn) {
  for(int i = 0; i < 4; i++)
    p[i] = (uint8_t)(lbn >> (24 - 8 * i));
}

/* system_len is where the PCI is put, the other two are only what is claimed.
 * The block is allocated so that the sanitizers see reads outside of it. */
static int decode(unsigned system_len, unsigned system_claim, unsigned pci_claim) {
  uint8_t *block = calloc(1, DVD_VIDEO_LB_LEN);
  uint8_t *p = block;
  int ret;

  if(!block)
    abort();

  p[2] = 1;
  p[3] = 0xba;
  p[4] = 0x44;
  p += PACK_LEN;

  put_header(p, 0xbb, system_claim);
  p += 6 + system_len;

  if(p + 11 <= block + DVD_VIDEO_LB_LEN) {
    put_header(p, 0xbf, pci_claim);
    put_lbn(p + 7, PCI_LBN);
  }
  p += 6 + PCI_BYTES;

  if(p + 15 <= block + DVD_VIDEO_LB_LEN) {
    put_header(p, 0xbf, DSI_BYTES);
    p[6] = 1;
    put_lbn(p + 11, DSI_LBN);
  }

  memset(&pci, 0, sizeof(pci));
  memset(&dsi, 0, sizeof(dsi));
  ret = dvdnav_decode_packet(&nav, block, &dsi, &pci);
  free(block);
  return ret;
}

int main(void) {
  /* the DSI of a valid NAV packet ends with the block */
  check(decode(SYSTEM_LEN, SYSTEM_LEN, PCI_BYTES) == 1, "valid packet");
  check(pci.pci_gi.nv_pck_lbn == PCI_LBN, "valid packet, PCI");
  check(dsi.dsi_gi.nv_pck_lbn == DSI_LBN, "valid packet, DSI");

  check(decode(SYSTEM_LEN, 0xffff, PCI_BYTES) == 0, "system header outside of the block");
  check(decode(1936, 1936, PCI_BYTES) == 0, "PCI across the end of the block");
  check(pci.pci_gi.nv_pck_lbn == 0, "PCI across the end of the block, not read");

  check(decode(SYSTEM_LEN, SYSTEM_LEN, 0xffff) == 1, "DSI outside of the block");
  check(pci.pci_gi.nv_pck_lbn == PCI_LBN, "DSI outside of the block, PCI");
  check(dsi.dsi_gi.nv_pck_lbn == 0, "DSI outside of the block, not read");

  check(decode(SYSTEM_LEN + 1, SYSTEM_LEN + 1, PCI_BYTES) == 1, "DSI across the end of the block");
  check(dsi.dsi_gi.nv_pck_lbn == 0, "DSI across the end of the block, not read");

  return fails != 0;
}
