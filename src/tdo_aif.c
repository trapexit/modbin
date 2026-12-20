/*
  ISC License

  Copyright (c) 2020, Antonio SJ Musumeci <trapexit@spawn.link>

  Permission to use, copy, modify, and/or distribute this software for any
  purpose with or without fee is hereby granted, provided that the above
  copyright notice and this permission notice appear in all copies.

  THE SOFTWARE IS PROVIDED "AS IS" AND THE AUTHOR DISCLAIMS ALL WARRANTIES
  WITH REGARD TO THIS SOFTWARE INCLUDING ALL IMPLIED WARRANTIES OF
  MERCHANTABILITY AND FITNESS. IN NO EVENT SHALL THE AUTHOR BE LIABLE FOR
  ANY SPECIAL, DIRECT, INDIRECT, OR CONSEQUENTIAL DAMAGES OR ANY DAMAGES
  WHATSOEVER RESULTING FROM LOSS OF USE, DATA OR PROFITS, WHETHER IN AN
  ACTION OF CONTRACT, NEGLIGENCE OR OTHER TORTIOUS ACTION, ARISING OUT OF
  OR IN CONNECTION WITH THE USE OR PERFORMANCE OF THIS SOFTWARE.
*/

#include "tdo_aif.h"

#include <assert.h>
#include <inttypes.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <strings.h>
#include <time.h>

#define TDO_HEADER_OFFSET 0x2C
#define DEBUG_OFFSET      0x40
#define SUBSYSTYPE_OFFSET 0x88
#define TYPE_OFFSET       0x89
#define PRIORITY_OFFSET   0x8A
#define VERSION_OFFSET    0x94
#define REVISION_OFFSET   0x95
#define FLAGS_OFFSET      0xA4
#define OSVERSION_OFFSET  0xA5
#define OSREVISION_OFFSET 0xA6
#define STACK_OFFSET      0xA8
#define FREESPACE_OFFSET  0xAC
#define SIG_OFFSET_OFFSET 0xB0
#define SIG_SIZE_OFFSET   0xB4
#define MAXUSECS_OFFSET   0xB8
#define NAME_OFFSET       0xC0
#define NAME_SIZE         32
#define TIME_OFFSET       (NAME_OFFSET + NAME_SIZE)

// Unix seconds at 1993-01-01 00:00:00 GMT, the Portfolio epoch.
#define TDO_EPOCH_UNIX_SECONDS INT64_C(725846400)

#define TDO_HEADER_VALUE 0x40
#define DEBUG_VALUE      0xEF00010A
#define NODEBUG_VALUE    0xE1A02002

#define KERNELNODE 1

#define FOLIONODE  4
#define TASKNODE   5
#define DEVICENODE 15


static
void
set_byte(uint8_t *buf_,
         size_t   off_,
         uint8_t  val_)
{
  buf_[off_] = val_;
}

static
void
set_word(uint8_t  *buf_,
         size_t    off_,
         uint32_t  val_)
{
  buf_[off_ + 0] = ((uint8_t)(val_ >> 24));
  buf_[off_ + 1] = ((uint8_t)(val_ >> 16));
  buf_[off_ + 2] = ((uint8_t)(val_ >>  8));
  buf_[off_ + 3] = ((uint8_t)(val_ >>  0));
}

static
uint8_t
get_byte(const uint8_t *buf_,
         size_t         off_)
{
  return buf_[off_];
}

static
uint32_t
get_word(const uint8_t *buf_,
         size_t         off_)
{
  return ((((uint32_t)buf_[off_ + 0]) << 24) |
          (((uint32_t)buf_[off_ + 1]) << 16) |
          (((uint32_t)buf_[off_ + 2]) <<  8) |
           ((uint32_t)buf_[off_ + 3]));
}

// The marker is one bit of the workspace word; keep the other bits.
void
tdo_aif_set_3do_flag(void *buf_)
{
  set_byte(buf_,TDO_HEADER_OFFSET,(get_byte(buf_,TDO_HEADER_OFFSET) | TDO_HEADER_VALUE));
}

void
tdo_aif_set_workspace(void   *buf_,
                      uint32_t  val_)
{
  set_word(buf_,TDO_HEADER_OFFSET,val_);
}

void
tdo_aif_reset_3do_flag(void *buf_)
{
  set_byte(buf_,TDO_HEADER_OFFSET,(get_byte(buf_,TDO_HEADER_OFFSET) & ~TDO_HEADER_VALUE));
}

void
tdo_aif_set_debug(void *buf_)
{
  tdo_aif_set_3do_flag(buf_);
  set_word(buf_,DEBUG_OFFSET,DEBUG_VALUE);
}

void
tdo_aif_set_nodebug(void *buf_)
{
  tdo_aif_set_3do_flag(buf_);
  set_word(buf_,DEBUG_OFFSET,NODEBUG_VALUE);
}

void
tdo_aif_set_priority(void    *buf_,
                     uint8_t  val_)
{
  tdo_aif_set_3do_flag(buf_);
  set_byte(buf_,PRIORITY_OFFSET,val_);
}

void
tdo_aif_set_subsystype(void    *buf_,
                       uint8_t  val_)
{
  tdo_aif_set_3do_flag(buf_);
  set_byte(buf_,SUBSYSTYPE_OFFSET,val_);
}

void
tdo_aif_set_type(void    *buf_,
                 uint8_t  val_)
{
  tdo_aif_set_3do_flag(buf_);
  set_byte(buf_,TYPE_OFFSET,val_);
}


void
tdo_aif_set_version(void    *buf_,
                    uint8_t  val_)
{
  tdo_aif_set_3do_flag(buf_);
  set_byte(buf_,VERSION_OFFSET,val_);
}

void
tdo_aif_set_revision(void    *buf_,
                      uint8_t  val_)
{
  tdo_aif_set_3do_flag(buf_);
  set_byte(buf_,REVISION_OFFSET,val_);
}


void
tdo_aif_set_flags(void    *buf_,
                  uint8_t  val_)
{
  tdo_aif_set_3do_flag(buf_);
  set_byte(buf_,FLAGS_OFFSET,val_);
}

void
tdo_aif_set_osversion(void    *buf_,
                      uint8_t  val_)
{
  tdo_aif_set_3do_flag(buf_);
  set_byte(buf_,OSVERSION_OFFSET,val_);
}

void
tdo_aif_set_osrevision(void    *buf_,
                       uint8_t  val_)
{
  tdo_aif_set_3do_flag(buf_);
  set_byte(buf_,OSREVISION_OFFSET,val_);
}

void
tdo_aif_set_stack(void     *buf_,
                  uint32_t  val_)
{
  tdo_aif_set_3do_flag(buf_);
  set_word(buf_,STACK_OFFSET,val_);
}

void
tdo_aif_set_freespace(void     *buf_,
                      uint32_t  val_)
{
  tdo_aif_set_3do_flag(buf_);
  set_word(buf_,FREESPACE_OFFSET,val_);
}

void
tdo_aif_set_maxusecs(void     *buf_,
                     uint32_t  val_)
{
  tdo_aif_set_3do_flag(buf_);
  set_word(buf_,MAXUSECS_OFFSET,val_);
}

void
tdo_aif_set_sig_offset(void     *buf_,
                       uint32_t  val_)
{
  tdo_aif_set_3do_flag(buf_);
  set_word(buf_,SIG_OFFSET_OFFSET,val_);
}

void
tdo_aif_set_sig_size(void     *buf_,
                     uint32_t  val_)
{
  tdo_aif_set_3do_flag(buf_);
  set_word(buf_,SIG_SIZE_OFFSET,val_);
}


void
tdo_aif_set_name(void       *buf_,
                 const char *val_)
{
  char *name = &((char*)buf_)[NAME_OFFSET];

  strncpy(name,val_,(NAME_SIZE - 1));
  name[NAME_SIZE - 1] = '\0';
  tdo_aif_set_3do_flag(buf_);
}


void
tdo_aif_set_time(void *buf_)
{
  const time_t now = time(NULL);

  if((now < TDO_EPOCH_UNIX_SECONDS) || ((now - TDO_EPOCH_UNIX_SECONDS) > UINT32_MAX))
    {
      fprintf(stderr,"WARNING: cannot represent current time in the 3DO header\n");
      return;
    }

  set_word(buf_,TIME_OFFSET,(uint32_t)(now - TDO_EPOCH_UNIX_SECONDS));
}


uint8_t
tdo_aif_get_3do_flag(void *buf_)
{
  return get_byte(buf_,TDO_HEADER_OFFSET);
}

uint32_t
tdo_aif_get_debug(void *buf_)
{
  return get_word(buf_,DEBUG_OFFSET);
}

uint8_t
tdo_aif_get_priority(void *buf_)
{
  return get_byte(buf_,PRIORITY_OFFSET);
}

uint8_t
tdo_aif_get_subsystype(void *buf_)
{
  return get_byte(buf_,SUBSYSTYPE_OFFSET);
}

const
char*
tdo_aif_get_subsystype_str(uint8_t b_)
{
  switch(b_)
    {
    case 0:
      return "none";
    case KERNELNODE:
      return "KERNELNODE";
    }

  return ":unknown:";
}

uint8_t
tdo_aif_get_type(void *buf_)
{
  return get_byte(buf_,TYPE_OFFSET);
}

const
char*
tdo_aif_get_type_str(uint8_t b_)
{
  switch(b_)
    {
    case 0:
      return "none";
    case FOLIONODE:
      return "FOLIONODE";
    case TASKNODE:
      return "TASKNODE";
    case DEVICENODE:
      return "DEVICENODE";
    }

  return ":unknown:";
}

uint8_t
tdo_aif_get_version(void *buf_)
{
  return get_byte(buf_,VERSION_OFFSET);
}


uint8_t
tdo_aif_get_revision(const void *buf_)
{
  assert(buf_ != NULL);
  return get_byte(buf_,REVISION_OFFSET);
}


uint8_t
tdo_aif_get_flags(void *buf_)
{
  return get_byte(buf_,FLAGS_OFFSET);
}


static
void
_print_flags(FILE   *output_,
             uint8_t flags_)
{
  // Portfolio _3DO_Flags in bit order, starting at the least significant bit.
  static const char *const names[] =
    {
      "permstack",
      "privilege",
      "userapp",
      "lunch",
      "noresetok",
      "datadiscok"
    };
  unsigned unknown = flags_;
  const char *separator = "";

  fprintf(output_,"  flags: 0x%.2x (%d) [",flags_,flags_);
  if(flags_ == 0)
    fputs("none",output_);
  for(size_t i = 0; i < (sizeof(names) / sizeof(names[0])); i++)
    {
      const unsigned mask = (1U << i);

      if((flags_ & mask) == 0)
        continue;
      fprintf(output_,"%s%s",separator,names[i]);
      separator = ",";
      unknown &= ~mask;
    }

  if(unknown != 0)
    fprintf(output_,"%sunknown:0x%.2x",separator,unknown);
  fputs("]\n",output_);
}


uint8_t
tdo_aif_get_osversion(void *buf_)
{
  return get_byte(buf_,OSVERSION_OFFSET);
}

uint8_t
tdo_aif_get_osrevision(void *buf_)
{
  return get_byte(buf_,OSREVISION_OFFSET);
}

uint32_t
tdo_aif_get_stack(void *buf_)
{
  return get_word(buf_,STACK_OFFSET);
}

uint32_t
tdo_aif_get_freespace(void *buf_)
{
  return get_word(buf_,FREESPACE_OFFSET);
}

uint32_t
tdo_aif_get_maxusecs(void *buf_)
{
  return get_word(buf_,MAXUSECS_OFFSET);
}

uint32_t
tdo_aif_get_sig_offset(void *buf_)
{
  return get_word(buf_,SIG_OFFSET_OFFSET);
}

uint32_t
tdo_aif_get_sig_size(void *buf_)
{
  return get_word(buf_,SIG_SIZE_OFFSET);
}

const
char*
tdo_aif_get_name(void *buf_)
{
  return &((const char*)buf_)[NAME_OFFSET];
}

uint32_t
tdo_aif_get_time(void *buf_)
{
  return get_word(buf_,TIME_OFFSET);
}


const
char*
tdo_aif_get_time_str(void *buf_)
{
  const int64_t seconds = (TDO_EPOCH_UNIX_SECONDS + tdo_aif_get_time(buf_));
  const time_t t = (time_t)seconds;
  char *str;

  if(t != seconds)
    return "out of range";
  str = ctime(&t);
  if(str == NULL)
    return "unavailable";
  str[strcspn(str,"\n")] = '\0';
  return str;
}


void
tdo_aif_reset_debug(void *buf_)
{
  set_word(buf_,DEBUG_OFFSET,0xE1A00000);
}

void
tdo_aif_reset(void   *buf_,
              size_t *size_)
{
  tdo_aif_reset_debug(buf_);
  tdo_aif_set_priority(buf_,0x00);
  tdo_aif_set_subsystype(buf_,0x00);
  tdo_aif_set_type(buf_,0x00);
  tdo_aif_set_version(buf_,0x00);
  tdo_aif_set_revision(buf_,0x00);
  tdo_aif_set_flags(buf_,0x00);
  tdo_aif_set_osversion(buf_,0x18);
  tdo_aif_set_osrevision(buf_,0x00);
  tdo_aif_set_stack(buf_,0x00000000);
  tdo_aif_set_freespace(buf_,0x00000000);
  tdo_aif_set_maxusecs(buf_,0x00000000);
  if(tdo_aif_has_sig(buf_) &&
     (tdo_aif_get_sig_offset(buf_) >= TDO_AIF_HEADER_SIZE) &&
     (tdo_aif_get_sig_offset(buf_) <= *size_))
    *size_ = tdo_aif_get_sig_offset(buf_);
  tdo_aif_set_sig_offset(buf_,0x00000000);
  tdo_aif_set_sig_size(buf_,0x00000000);
  tdo_aif_set_name(buf_,"");
  set_word(buf_,TIME_OFFSET,0);
  tdo_aif_reset_3do_flag(buf_);
}

bool
tdo_aif_has_sig(void *buf_)
{
  return (tdo_aif_get_sig_size(buf_) != 0);
}

bool
tdo_aif_is_aif(void   *buf_,
               size_t  size_)
{
  if(size_ < 256)
    return false;

  if(get_word(buf_,0) != TDO_AIF_NOP_INSTR && get_byte(buf_,0) != TDO_AIF_BL_OPCODE)
    return false;

  // A signature must follow the header and end exactly at the end of the file.
  if(tdo_aif_has_sig(buf_))
    {
      const uint64_t offset = tdo_aif_get_sig_offset(buf_);

      if((offset < TDO_AIF_HEADER_SIZE) ||
         ((offset + tdo_aif_get_sig_size(buf_)) != size_))
        return false;
    }

  return true;
}

void
tdo_aif_print_signature(FILE *output_,
                        void *buf_)
{
  uint8_t *buf;
  uint32_t offset;
  uint32_t size;

  buf    = buf_;
  offset = tdo_aif_get_sig_offset(buf_);
  size   = tdo_aif_get_sig_size(buf_);

  fprintf(output_,"  signature: ");

  if((offset != 0) && (size != 0))
    {
      for(uint8_t *p = &buf[offset], *e = p + size; p < e;)
        {
          for(uint32_t i = 0; (i < 16) && (p < e); i++, p++)
            fprintf(output_,"%.2x",*p);
          fprintf(output_,"\n             ");
        }
      fprintf(output_,"\n");
    }
  else
    {
      fprintf(output_, "none\n");
    }
}

void
tdo_aif_print(FILE *output_,
              void *buf_)
{
  uint8_t b;
  uint32_t w;

  fprintf(output_,"AIF header:\n");

  b = get_byte(buf_,0);
  w = get_word(buf_,0);
  fprintf(output_,"  compressed: ");
  if(w == TDO_AIF_NOP_INSTR)
    fprintf(output_,"no");
  else if(b == TDO_AIF_BL_OPCODE)
    fprintf(output_,"yes");
  else
    fprintf(output_,"unknown value");
  fprintf(output_," - 0x%.08x\n",w);

  b = get_byte(buf_,4);
  w = get_word(buf_,4);
  fprintf(output_,"  self-relocating: ");
  if(w == TDO_AIF_NOP_INSTR)
    fprintf(output_,"no");
  else if(b == TDO_AIF_BL_OPCODE)
    fprintf(output_,"yes");
  else
    fprintf(output_,"unknown value");
  fprintf(output_," - 0x%.08x\n",w);

  b = tdo_aif_get_3do_flag(buf_);
  if((b & TDO_HEADER_VALUE) == 0)
    {
      fprintf(output_,"3DO header information has not been set\n");
      return;
    }

  fprintf(output_,"3DO header:\n");

  fprintf(output_,"  name: %s\n",tdo_aif_get_name(buf_));

  fprintf(output_,
          "  time: %" PRIu32 " [%s]\n",
          tdo_aif_get_time(buf_),
          tdo_aif_get_time_str(buf_));

  w = tdo_aif_get_debug(buf_);
  switch(w)
    {
    case DEBUG_VALUE:
      fprintf(output_,"  debugging enabled: 0x%.8x\n",w);
      break;
    case NODEBUG_VALUE:
      fprintf(output_,"  debugging disabled: 0x%.8x\n",w);
      break;
    default:
      fprintf(output_,"  debugging not set: 0x%.8x\n",w);
      break;
    }

  b = tdo_aif_get_subsystype(buf_);
  fprintf(output_,
          "  subsystype: 0x%.2x (%d) [%s]\n",
          b,
          b,
          tdo_aif_get_subsystype_str(b));

  b = tdo_aif_get_type(buf_);
  fprintf(output_,
          "  type: 0x%.2x (%d) [%s]\n",
          b,
          b,
          tdo_aif_get_type_str(b));

  b = tdo_aif_get_priority(buf_);
  fprintf(output_,"  priority: 0x%.2x (%d)\n",b,b);

  b = tdo_aif_get_version(buf_);
  fprintf(output_,"  version: 0x%.2x (%d)\n",b,b);

  b = tdo_aif_get_revision(buf_);
  fprintf(output_,"  revision: 0x%.2x (%d)\n",b,b);

  _print_flags(output_,tdo_aif_get_flags(buf_));

  b = tdo_aif_get_osversion(buf_);
  fprintf(output_,"  osversion: 0x%.2x (%d)\n",b,b);

  b = tdo_aif_get_osrevision(buf_);
  fprintf(output_,"  osrevision: 0x%.2x (%d)\n",b,b);

  w = tdo_aif_get_stack(buf_);
  fprintf(output_,"  stack size: 0x%.8" PRIx32 " (%" PRIu32 ")\n",w,w);

  w = tdo_aif_get_freespace(buf_);
  fprintf(output_,"  freespace: 0x%.8" PRIx32 " (%" PRIu32 ")\n",w,w);

  w = tdo_aif_get_maxusecs(buf_);
  fprintf(output_,"  max usecs: 0x%.8" PRIx32 " (%" PRIu32 ")\n",w,w);

  w = tdo_aif_get_sig_offset(buf_);
  fprintf(output_,"  sig offset: 0x%.8" PRIx32 " (%" PRIu32 ")\n",w,w);

  w = tdo_aif_get_sig_size(buf_);
  fprintf(output_,"  sig size: 0x%.8" PRIx32 " (%" PRIu32 ")\n",w,w);

  tdo_aif_print_signature(output_,buf_);
}
