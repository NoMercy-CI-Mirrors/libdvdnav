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

#include "dvdnav/dvdnav.h"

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

  char         *path;           /* the disc without the zone suffix */

  void                *priv;
  dvdnav_logger_cb     logcb;
} audio_nav_t;

/* path is the disc without the zone suffix */
audio_nav_t *audio_nav_open(void *priv, const dvdnav_logger_cb *logcb,
                            const char *path);

int audio_nav_reset(audio_nav_t *audio);

/* the caller sets its own copy to NULL first */
/* or both free the same files */
audio_nav_t *audio_nav_dup(const audio_nav_t *src);

void audio_nav_close(audio_nav_t *audio);

#endif /* LIBDVDNAV_AUDIO_NAV_H */
