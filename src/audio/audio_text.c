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

#include "audio_nav.h"

#define TEXT_ID "DVDATXTDT-MG"
#define TEXT_LIMIT (1u << 20)
#define TEXT_TERMINATOR 0x09

#define TEXT_MGI_SIZE 20
#define TEXT_LU_SRP_SIZE 8
#define TEXT_LUI_SIZE 4
#define TEXT_GROUPS 9
#define TEXT_LU_HEAD (TEXT_LUI_SIZE + 2 + 2 * TEXT_GROUPS + 2 * TEXT_GROUPS)
#define TEXT_SRP_SIZE 4
#define TEXT_DT_HEAD 4

#define TEXT_CHARSET_LATIN1 0x11
#define TEXT_CHARSET_SJIS   0x13

#define TEXT_STRUCTURE_LAST 0x2f
#define TEXT_STRUCTURE_ALBUM 0x01
#define TEXT_STRUCTURE_GROUP 0x02
#define TEXT_STRUCTURE_TRACK 0x03
#define TEXT_STRUCTURE_INDEX 0x04
#define TEXT_STRUCTURE_SPOTLIGHT 0x05

static unsigned text_be16(const uint8_t *p) {
  return (p[0] << 8) | p[1];
}

static uint32_t text_be32(const uint8_t *p) {
  return ((uint32_t)p[0] << 24) | (p[1] << 16) | (p[2] << 8) | p[3];
}

void audio_text_free(audio_nav_t *audio) {
  free(audio->text);
  audio->text = NULL;
  audio->text_size = 0;
  audio->text_tried = 0;
}

static uint8_t *audio_text_read(dvd_file_t *file, uint32_t sector, uint32_t *size) {
  uint8_t head[TEXT_MGI_SIZE];
  int32_t start = sector * DVD_VIDEO_LB_LEN;
  uint8_t *data;

  if(DVDFileSeek(file, start) != start
     || DVDReadBytes(file, head, sizeof(head)) != (ssize_t)sizeof(head)
     || memcmp(head, TEXT_ID, sizeof(TEXT_ID) - 1) != 0)
    return NULL;

  *size = text_be32(head + 16) + 1;
  if(*size < TEXT_MGI_SIZE || *size > TEXT_LIMIT)
    return NULL;

  data = malloc(*size);
  if(data && (DVDFileSeek(file, start) != start
              || DVDReadBytes(file, data, *size) != (ssize_t)*size)) {
    free(data);
    data = NULL;
  }
  return data;
}

static void audio_text_load(audio_nav_t *audio) {
  static const dvd_read_domain_t copies[] = { DVD_READ_INFO_FILE, DVD_READ_INFO_BACKUP_FILE };
  uint32_t sector;

  audio->text_tried = 1;
  if(!audio->amgi || !audio->amgi->amgi_mat || !audio->dvd)
    return;

  sector = audio->amgi->amgi_mat->txtdt_mgi_sa;
  if(!sector || sector > INT32_MAX / DVD_VIDEO_LB_LEN)
    return;

  for(int i = 0; i < 2 && !audio->text; i++) {
    dvd_file_t *file = DVDOpenFile(audio->dvd, 0, copies[i]);

    if(!file)
      continue;
    audio->text = audio_text_read(file, sector, &audio->text_size);
    DVDCloseFile(file);
  }
}

static int audio_text_find_unit(const audio_nav_t *audio, const char *lang,
                                const uint8_t **unit, uint32_t *unit_size, int *charset) {
  const uint8_t *mg = audio->text;
  unsigned count = text_be16(mg + 14);
  int found = -1;

  if(count == 0 || TEXT_MGI_SIZE + (uint64_t)count * TEXT_LU_SRP_SIZE > audio->text_size)
    return 0;

  for(unsigned i = 0; i < count && found < 0; i++) {
    const uint8_t *srp = mg + TEXT_MGI_SIZE + i * TEXT_LU_SRP_SIZE;

    if(lang && lang[0] && lang[1] && srp[0] == (uint8_t)lang[0] && srp[1] == (uint8_t)lang[1])
      found = i;
  }
  if(found < 0)
    found = 0;

  {
    const uint8_t *srp = mg + TEXT_MGI_SIZE + found * TEXT_LU_SRP_SIZE;
    uint32_t start = text_be32(srp + 4);
    uint32_t end;

    if(start > audio->text_size || audio->text_size - start < TEXT_LU_HEAD)
      return 0;
    end = start + text_be16(mg + start + 2);
    if(end >= audio->text_size)
      end = audio->text_size - 1;
    if(end < start + TEXT_LU_HEAD)
      return 0;

    *unit = mg + start;
    *unit_size = end - start + 1;
    *charset = srp[3];
  }
  return 1;
}

static const char *audio_text_charset(int charset) {
  if(charset == TEXT_CHARSET_LATIN1)
    return "ISO-8859-1";
  if(charset == TEXT_CHARSET_SJIS)
    return "SHIFT_JIS";
  return NULL;
}

static char *audio_text_copy(const uint8_t *text, size_t length) {
  char *out = malloc(length + 1);

  if(!out)
    return NULL;
  memcpy(out, text, length);
  out[length] = '\0';
  return out;
}

char *audio_text_get(audio_nav_t *audio, const char *lang, int level, int aott,
                     int group, int track, int sub, int item, const char **charset_name) {
  const uint8_t *unit, *dt;
  uint32_t unit_size, dt_size;
  int charset;
  unsigned first, count, i;

  if(!audio)
    return NULL;
  if(!audio->text_tried)
    audio_text_load(audio);
  if(!audio->text || !audio_text_find_unit(audio, lang, &unit, &unit_size, &charset))
    return NULL;

  if(level == 1)
    first = TEXT_LU_HEAD + TEXT_DT_HEAD;
  else if(group >= 1 && group <= TEXT_GROUPS)
    first = text_be16(unit + TEXT_LUI_SIZE + 2 + 2 * (group - 1)
                      + (aott ? 2 * TEXT_GROUPS : 0));
  else
    return NULL;
  if(!first || first < TEXT_LU_HEAD || first >= unit_size)
    return NULL;

  dt = unit + TEXT_LU_HEAD;
  dt_size = unit_size - TEXT_LU_HEAD;
  if(dt_size < TEXT_DT_HEAD)
    return NULL;
  count = text_be16(dt);
  if(TEXT_DT_HEAD + (uint64_t)count * TEXT_SRP_SIZE > dt_size)
    count = (dt_size - TEXT_DT_HEAD) / TEXT_SRP_SIZE;

  first = (first - TEXT_LU_HEAD - TEXT_DT_HEAD) / TEXT_SRP_SIZE;
  if(first >= count)
    return NULL;
  if(level == 1 && dt[TEXT_DT_HEAD] != TEXT_STRUCTURE_ALBUM)
    return NULL;

  i = first;
  if(level >= 3) {
    int seen = 0;

    for(i = first + 1; i < count; i++) {
      int code = dt[TEXT_DT_HEAD + i * TEXT_SRP_SIZE];

      if(code <= TEXT_STRUCTURE_GROUP && code != 0)
        return NULL;
      if(code == TEXT_STRUCTURE_TRACK && ++seen == track)
        break;
    }
    if(i >= count)
      return NULL;
  }

  if(level >= 4) {
    int seen = 0;

    for(i++; i < count; i++) {
      int code = dt[TEXT_DT_HEAD + i * TEXT_SRP_SIZE];

      if(code != 0 && code <= TEXT_STRUCTURE_TRACK)
        return NULL;
      if(code == level && ++seen == sub)
        break;
    }
    if(i >= count)
      return NULL;
  }

  for(i++; i < count; i++) {
    const uint8_t *srp = dt + TEXT_DT_HEAD + i * TEXT_SRP_SIZE;

    if(srp[0] <= TEXT_STRUCTURE_LAST)
      break;
    if(item == 0 || srp[0] == item) {
      unsigned start = text_be16(srp + 2);
      size_t length = 0;

      if(!start || start >= dt_size)
        return NULL;
      while(start + length < dt_size && dt[start + length] != TEXT_TERMINATOR)
        length++;
      *charset_name = audio_text_charset(charset);
      return *charset_name ? audio_text_copy(dt + start, length) : NULL;
    }
  }

  return NULL;
}

#define RTI_SUB_STREAM_ID 0x48
#define RTI_ID_TEXT 0x00
#define RTI_LU_SRPS 8
#define RTI_LU_SRP_SIZE 8
#define RTI_LU_HEAD 8
#define RTI_CARRIAGE_RETURN 0x0d
#define RTI_REPEAT_FLAG 0x80

static int audio_pack_find_packet(const uint8_t *block, const uint8_t **packet) {
  for(int i = 14; i < 2030; i++) {
    if(block[i] == 0x00 && block[i + 1] == 0x00 && block[i + 2] == 0x01 && block[i + 3] == 0xbd) {
      *packet = block + i;
      return 1;
    }
  }
  return 0;
}

dvdnav_status_t dvdnav_dvda_parse_realtime_text(const uint8_t *block, const char *lang,
                                                dvdnav_dvda_text_page_t *page) {
  const uint8_t *packet, *end, *data, *unit = NULL;
  size_t length, size;
  int charset = 0;
  unsigned found = 0;

  if(!block || !page)
    return DVDNAV_STATUS_ERR;
  memset(page, 0, sizeof(*page));
  if(!audio_pack_find_packet(block, &packet))
    return DVDNAV_STATUS_ERR;

  end = block + 2048;
  length = ((size_t)packet[4] << 8) | packet[5];
  if(packet + 6 + length < end)
    end = packet + 6 + length;
  if(end - packet < 14 || !(packet[7] & 0x80) || packet + 9 + packet[8] + 5 > end)
    return DVDNAV_STATUS_ERR;

  page->pts = ((int64_t)(packet[9] & 0x0e) << 29) | ((int64_t)packet[10] << 22)
              | ((int64_t)(packet[11] & 0xfe) << 14) | ((int64_t)packet[12] << 7)
              | (packet[13] >> 1);

  data = packet + 9 + packet[8];
  if(end - data < 5 || data[0] != RTI_SUB_STREAM_ID
     || (data[4 + 0] & 0x0f) != RTI_ID_TEXT || data[3] < 1 || data[3] > 8
     || end - data < 4 + data[3])
    return DVDNAV_STATUS_ERR;
  data += 4 + data[3];
  size = end - data;
  if(size < RTI_LU_SRPS * RTI_LU_SRP_SIZE + RTI_LU_HEAD)
    return DVDNAV_STATUS_ERR;

  for(int i = 0; i < RTI_LU_SRPS; i++) {
    const uint8_t *srp = data + i * RTI_LU_SRP_SIZE;
    unsigned start = text_be16(srp + 6);

    if(text_be16(srp) == 0)
      break;
    if(start < RTI_LU_SRPS * RTI_LU_SRP_SIZE || start + RTI_LU_HEAD > size)
      continue;
    if(!unit || (lang && lang[0] && lang[1] && srp[2] == (uint8_t)lang[0] && srp[3] == (uint8_t)lang[1])) {
      unit = data + start;
      charset = srp[5];
      found = i + 1;
      if(lang && lang[0] && srp[2] == (uint8_t)lang[0] && srp[3] == (uint8_t)lang[1])
        break;
    }
  }
  if(!found)
    return DVDNAV_STATUS_ERR;

  {
    size_t text_size = text_be16(unit);
    size_t room = (size_t)(data + size - (unit + RTI_LU_HEAD));
    char *text;

    if(text_size > room)
      text_size = room;
    while(text_size > 0 && unit[RTI_LU_HEAD + text_size - 1] == RTI_CARRIAGE_RETURN)
      text_size--;
    page->repeat = (unit[3] & RTI_REPEAT_FLAG) != 0;
    page->display_ticks = text_be32(unit + 4);
    page->charset = audio_text_charset(charset);
    text = page->charset ? audio_text_copy(unit + RTI_LU_HEAD, text_size) : NULL;
    if(!text)
      return DVDNAV_STATUS_ERR;
    for(char *c = text; *c; c++)
      if(*c == RTI_CARRIAGE_RETURN)
        *c = '\n';
    page->text = text;
  }
  return DVDNAV_STATUS_OK;
}
