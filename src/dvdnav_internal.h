/*
 * Copyright (C) 2001-2004 Rich Wareham <richwareham@users.sourceforge.net>
 *
 * This file is part of libdvdnav, a DVD navigation library.
 *
 * libdvdnav is free software; you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation; either version 2 of the License, or
 * (at your option) any later version.
 *
 * libdvdnav is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License along
 * with libdvdnav; if not, write to the Free Software Foundation, Inc.,
 * 51 Franklin Street, Fifth Floor, Boston, MA 02110-1301 USA.
 */

#ifndef LIBDVDNAV_DVDNAV_INTERNAL_H
#define LIBDVDNAV_DVDNAV_INTERNAL_H

#ifdef HAVE_CONFIG_H
#include "config.h"
#endif

#ifdef _WIN32

/* pthread_mutex_* wrapper for win32 */
#include <windows.h>
#include <process.h>
typedef CRITICAL_SECTION pthread_mutex_t;
#define pthread_mutex_init(a, b) InitializeCriticalSection(a)
#define pthread_mutex_lock(a)    EnterCriticalSection(a)
#define pthread_mutex_unlock(a)  LeaveCriticalSection(a)
#define pthread_mutex_destroy(a) DeleteCriticalSection(a)

#ifndef HAVE_GETTIMEOFDAY
/* replacement gettimeofday implementation */
#include <sys/timeb.h>
static inline int _private_gettimeofday( struct timeval *tv, void *tz )
{
  struct timeb t;
  ftime( &t );
  tv->tv_sec = t.time;
  tv->tv_usec = t.millitm * 1000;
  return 0;
}
#define gettimeofday(TV, TZ) _private_gettimeofday((TV), (TZ))
#endif

#include <io.h> /* read() */
#define lseek64 _lseeki64

#else

#include <pthread.h>

#endif /* _WIN32 */

#ifdef __ANDROID__
# undef  lseek
# define lseek lseek64
# undef  off_t
# define off_t off64_t
#endif

/* where should libdvdnav write its messages (stdout/stderr) */
#define MSG_OUT stderr

/* Maximum length of an error string */
#define MAX_ERR_LEN 255

#ifndef DVD_VIDEO_LB_LEN
#define DVD_VIDEO_LB_LEN 2048
#endif

typedef enum {
  DSI_ILVU_PRE   = 1 << 15, /* set during the last 3 VOBU preceding an interleaved block. */
  DSI_ILVU_BLOCK = 1 << 14, /* set for all VOBU in an interleaved block */
  DSI_ILVU_FIRST = 1 << 13, /* set for the first VOBU for a given angle or scene within a ILVU, or the first VOBU in the preparation (PREU) sequence */
  DSI_ILVU_LAST  = 1 << 12, /* set for the last VOBU for a given angle or scene within a ILVU, or the last VOBU in the preparation (PREU) sequence */
  DSI_ILVU_MASK  = 0xf000
} DSI_ILVU;

typedef struct read_cache_s read_cache_t;

/*
 * These are defined here because they are
 * not in ifo_types.h, they maybe one day
 */

#ifndef audio_status_t
typedef struct {
#ifdef WORDS_BIGENDIAN
  unsigned char available     : 1;
  unsigned char zero1         : 4;
  unsigned char stream_number : 3;
  uint8_t zero2;
#else
  uint8_t zero2;
  unsigned char stream_number : 3;
  unsigned char zero1         : 4;
  unsigned char available     : 1;
#endif
} ATTRIBUTE_PACKED audio_status_t;
#endif

#ifndef spu_status_t
typedef struct {
#ifdef WORDS_BIGENDIAN
  unsigned char available               : 1;
  unsigned char zero1                   : 2;
  unsigned char stream_number_4_3       : 5;
  unsigned char zero2                   : 3;
  unsigned char stream_number_wide      : 5;
  unsigned char zero3                   : 3;
  unsigned char stream_number_letterbox : 5;
  unsigned char zero4                   : 3;
  unsigned char stream_number_pan_scan  : 5;
#else
  unsigned char stream_number_pan_scan  : 5;
  unsigned char zero4                   : 3;
  unsigned char stream_number_letterbox : 5;
  unsigned char zero3                   : 3;
  unsigned char stream_number_wide      : 5;
  unsigned char zero2                   : 3;
  unsigned char stream_number_4_3       : 5;
  unsigned char zero1                   : 2;
  unsigned char available               : 1;
#endif
} ATTRIBUTE_PACKED spu_status_t;
#endif

/*
 * Describes a given time, and the closest sector, vobu and tmap index
 */
typedef struct {
  uint64_t            time;
  uint32_t            sector;
  uint32_t            vobu_idx;
  int32_t             tmap_idx;
} dvdnav_pos_data_t;

/*
 * Encapsulates cell data
 */
typedef struct {
  int32_t             idx;
  dvdnav_pos_data_t   *bgn;
  dvdnav_pos_data_t   *end;
} dvdnav_cell_data_t;

/*
 * Encapsulates common variables used by internal functions of jump_to_time
 */
typedef struct {
  vobu_admap_t        *admap;
  int32_t             admap_len;
  const vts_tmap_t    *tmap;
  int32_t             tmap_len;
  int32_t             tmap_interval;
} dvdnav_jump_args_t;

/*
 * Utility constants for jump_to_time
 */
#define TMAP_IDX_EDGE_BGN  -1
#define TMAP_IDX_EDGE_END  -2
#define JUMP_MODE_TIME_AFTER 1
#define JUMP_MODE_TIME_DEFAULT 0
#define JUMP_MODE_TIME_BEFORE -1

typedef struct dvdnav_vobu_s {
  int32_t vobu_start;  /* Logical Absolute. MAX needed is 0x300000 */
  int32_t vobu_length;
  int32_t blockN;      /* Relative offset */
  int32_t vobu_next;   /* Relative offset */
} dvdnav_vobu_t;

/** The main DVDNAV type **/

struct dvdnav_s {
  /* General data */
  char       *path;               /* Path to DVD device/dir */
  dvd_file_t *file;               /* Currently opened file */

  /* Position data */
  vm_position_t position_next;
  vm_position_t position_current;
  dvdnav_vobu_t vobu;

  /* NAV data */
  pci_t pci;
  dsi_t dsi;
  uint32_t last_cmd_nav_lbn;      /* detects when a command is issued on an already left NAV */

  /* Flags */
  int skip_still;                 /* Set when skipping a still */
  int sync_wait;                  /* applications should wait till they are in sync with us */
  int sync_wait_skip;             /* Set when skipping wait state */
  int spu_clut_changed;           /* The SPU CLUT changed */
  int started;                    /* vm_start has been called? */
  int use_read_ahead;             /* 1 - use read-ahead cache, 0 - don't */
  int pgc_based;                  /* positioning works PGC based instead of PG based */
  int cur_cell_time;              /* time expired since the beginning of the current cell, read from the dsi */

  /* VM */
  vm_t *vm;
  pthread_mutex_t vm_lock;

  /* private context and logger*/
  void *priv;
  dvdnav_logger_cb logcb;

  /* Read-ahead cache */
  read_cache_t *cache;

  struct audio_nav_s *audio;

  /* Errors */
  char err_str[MAX_ERR_LEN];
};

/** HELPER FUNCTIONS **/

int  dvdnav_audio_uses_video_vm(const dvdnav_t *this);
/* what to do after a video title started from the audio zone */
#define DVDNAV_VIDEO_CLOSE   0
#define DVDNAV_VIDEO_TO_MENU 1
void dvdnav_audio_video_leave(dvdnav_t *this, int to_menu);
int  dvdnav_audio_video_left_title(const dvdnav_t *this);
dvdnav_status_t dvdnav_audio_video_enter(dvdnav_t *this);
dvdnav_status_t dvdnav_audio_video_back_unlock(dvdnav_t *this, uint8_t **buf,
                                               int32_t *event, int32_t *len);
dvdnav_status_t dvdnav_audio_next_block(dvdnav_t *this, uint8_t **buf,
                                        int32_t *event, int32_t *len);

/* needs the vm lock because the video machine takes over from the audio zone and gives it back */
#define AUDIO_NAV_ACTIVE(this) \
    ((this)->audio && !dvdnav_audio_uses_video_vm(this))

/* the kinds of disc a call answers on */
/* a video title started from the audio zone counts as DVD-Video */
#define DVDNAV_ON_VIDEO 1
#define DVDNAV_ON_AUDIO 2
#define DVDNAV_ON_BOTH  (DVDNAV_ON_VIDEO | DVDNAV_ON_AUDIO)

/* every call that depends on the kind of disc and where it answers */
#define DVDNAV_DISC_CALLS(X) \
  X(GET_TITLE_STRING,           DVDNAV_ON_BOTH) \
  X(GET_SERIAL_STRING,          DVDNAV_ON_BOTH) \
  X(GET_VOLID_STRING,           DVDNAV_ON_BOTH) \
  X(GET_ANGLE_INFO,             DVDNAV_ON_BOTH) \
  X(GET_NUMBER_OF_ANGLES,       DVDNAV_ON_BOTH) \
  X(GET_ACTIVE_SPU_STREAM,      DVDNAV_ON_BOTH) \
  X(GET_VIDEO_ASPECT,           DVDNAV_ON_VIDEO) \
  X(GET_VIDEO_RESOLUTION,       DVDNAV_ON_VIDEO) \
  X(GET_VIDEO_FORMAT,           DVDNAV_ON_VIDEO) \
  X(GET_VIDEO_SCALE_PERMISSION, DVDNAV_ON_VIDEO) \
  X(AUDIO_STREAM_TO_LANG,       DVDNAV_ON_VIDEO) \
  X(AUDIO_STREAM_FORMAT,        DVDNAV_ON_VIDEO) \
  X(AUDIO_STREAM_CHANNELS,      DVDNAV_ON_VIDEO) \
  X(SPU_STREAM_TO_LANG,         DVDNAV_ON_VIDEO) \
  X(GET_AUDIO_LOGICAL_STREAM,   DVDNAV_ON_VIDEO) \
  X(GET_AUDIO_ATTR,             DVDNAV_ON_VIDEO) \
  X(GET_SPU_LOGICAL_STREAM,     DVDNAV_ON_VIDEO) \
  X(GET_SPU_ATTR,               DVDNAV_ON_VIDEO) \
  X(GET_ACTIVE_AUDIO_STREAM,    DVDNAV_ON_VIDEO) \
  X(TOGGLE_SPU_STREAM,          DVDNAV_ON_VIDEO) \
  X(ANGLE_CHANGE,               DVDNAV_ON_VIDEO) \
  X(GET_DISK_REGION_MASK,       DVDNAV_ON_VIDEO) \
  X(SET_REGION_MASK,            DVDNAV_ON_VIDEO) \
  X(SET_LANGUAGE,               DVDNAV_ON_VIDEO) \
  X(WAIT_SKIP,                  DVDNAV_ON_VIDEO) \
  X(PROGRAM_PLAY,               DVDNAV_ON_VIDEO) \
  X(GO_UP,                      DVDNAV_ON_BOTH) \
  X(TIME_SEARCH,                DVDNAV_ON_BOTH) \
  X(GET_POSITION_IN_TITLE,      DVDNAV_ON_VIDEO) \
  X(JUMP_TO_SECTOR_BY_TIME,     DVDNAV_ON_VIDEO) \
  X(GET_CURRENT_TIME,           DVDNAV_ON_BOTH) \
  X(SECTOR_SEARCH,              DVDNAV_ON_BOTH) \
  X(GET_POSITION,               DVDNAV_ON_BOTH)

#define DVDNAV_CALL_ID(call, discs)    DVDNAV_CALL_##call,
enum { DVDNAV_DISC_CALLS(DVDNAV_CALL_ID) DVDNAV_CALL_COUNT };

/* the same as AUDIO_NAV_ACTIVE and takes the vm lock itself
 * use it where the lock is not held */
int dvdnav_audio_active(dvdnav_t *this);

/* a call returns its empty value when the disc is not in its row
 * it takes the vm lock itself on a DVD-Audio handle */
int dvdnav_answers(dvdnav_t *this, int call);
#define DVDNAV_ANSWERS(this, call) dvdnav_answers(this, DVDNAV_CALL_##call)

void dvdnav_reset_state(dvdnav_t *this);

/* reads the PCI and DSI of a block of DVD_VIDEO_LB_LEN bytes
 * returns 1 if it is a NAV packet, 0 otherwise */
int32_t dvdnav_decode_packet(dvdnav_t *this, uint8_t *p,
                             dsi_t *nav_dsi, pci_t *nav_pci);

/* converts a dvd_time_t to PTS ticks */
DVDNAV_API int64_t dvdnav_convert_time(const dvd_time_t *time);

/** USEFUL MACROS **/

#ifdef __GNUC__
#define printerrf(format, args...) \
    do { if (this) snprintf(this->err_str, MAX_ERR_LEN, format, ## args); } while (0)
#else
#ifdef _MSC_VER
#define printerrf(str) \
    do { if (this) snprintf(this->err_str, MAX_ERR_LEN, str); } while (0)
#else
#define printerrf(...) \
    do { if (this) snprintf(this->err_str, MAX_ERR_LEN, __VA_ARGS__); } while (0)
#endif /* _MSC_VER */
#endif
#define printerr(str) \
    do { if (this) strncpy(this->err_str, str, MAX_ERR_LEN - 1); } while (0)

#endif /* LIBDVDNAV_DVDNAV_INTERNAL_H */
