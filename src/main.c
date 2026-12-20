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

// simple-opt stores only positional arguments: input and optional output.
#define SIMPLE_OPT_MAX_ARGC 2

#include "fileio.h"
#include "md5.h"
#include "simple-opt.h"
#include "tdo_aif.h"
#include "tdo_aif_compress.h"
#include "tdo_aif_signing.h"

#include <assert.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#define MODBIN_VERSION "1.5.0"

#define FLAG_OPTION(name_, description_)      \
  {                                           \
    .type        = SIMPLE_OPT_FLAG,           \
    .long_name   = (name_),                   \
    .description = (description_)             \
  }

#define UINT_OPTION(name_, max_, description_) \
  {                                            \
    .type            = SIMPLE_OPT_UNSIGNED,    \
    .long_name       = (name_),                \
    .arg_is_required = true,                   \
    .unsigned_max    = (max_),                 \
    .description     = (description_)          \
  }

// The enum order controls help output, not the order in which edits are applied.
enum Option
  {
    Option_HELP,
    Option_CLI_VERSION,
    Option_DEBUG,
    Option_NODEBUG,
    Option_COMPRESS,
    Option_DECOMPRESS,
    Option_WORKSPACE,
    Option_REVISION,
    Option_SUBSYSTYPE,
    Option_TYPE,
    Option_PRI,
    Option_VERSION,
    Option_FLAGS,
    Option_OSVERSION,
    Option_OSREVISION,
    Option_STACK,
    Option_FREESPACE,
    Option_MAXUSECS,
    Option_NAME,
    Option_TIME,
    Option_RESET,
    Option_SIGN,
    Option_END
  };

static const char *g_KEYS[] =
  {
    "app",
    "3do",
    NULL
  };

// simple-opt stores the parsed values directly in the option descriptors.
static struct simple_opt g_OPTIONS[] =
  {
    [Option_HELP] =
      {
        .type        = SIMPLE_OPT_FLAG,
        .short_name  = 'h',
        .long_name   = "help",
        .description = "print this help message and exit"
      },
    [Option_CLI_VERSION] =
      {
        .type        = SIMPLE_OPT_FLAG,
        .short_name  = 'V',
        .description = "print modbin version"
      },
    [Option_DEBUG]      = FLAG_OPTION("debug", "enable debugging"),
    [Option_NODEBUG]    = FLAG_OPTION("nodebug", "disable debugging"),
    [Option_COMPRESS]   = FLAG_OPTION("compress", "compress executable"),
    [Option_DECOMPRESS] = FLAG_OPTION("decompress", "decompress executable"),
    [Option_WORKSPACE]  = UINT_OPTION("workspace",
                                      UINT32_MAX,
                                      "set full AIF workspace word (0..4294967295)"),
    [Option_REVISION]   = UINT_OPTION("revision", UINT8_MAX, "set revision number (0..255)"),
    [Option_SUBSYSTYPE] = UINT_OPTION("subsystype", UINT8_MAX, "set folio subtype"),
    [Option_TYPE]       = UINT_OPTION("type", UINT8_MAX, "set folio node type"),
    [Option_PRI]        = UINT_OPTION("pri", UINT8_MAX, "set priority"),
    [Option_VERSION]    = UINT_OPTION("version", UINT8_MAX, "set version number"),
    [Option_FLAGS]      = UINT_OPTION("flags", UINT8_MAX, "set app flags"),
    [Option_OSVERSION]  = UINT_OPTION("osversion", UINT8_MAX, "set OS_version number"),
    [Option_OSREVISION] = UINT_OPTION("osrevision", UINT8_MAX, "set OS_revision number"),
    [Option_STACK]      = UINT_OPTION("stack", UINT32_MAX, "set stack size"),
    [Option_FREESPACE]  = UINT_OPTION("freespace", UINT32_MAX, "set freespace"),
    [Option_MAXUSECS]   = UINT_OPTION("maxusecs", UINT32_MAX, "set maximum usecs"),
    [Option_NAME] =
      {
        .type            = SIMPLE_OPT_STRING,
        .long_name       = "name",
        .arg_is_required = true,
        .description     = "executable name"
      },
    [Option_TIME]       = FLAG_OPTION("time", "set time"),
    [Option_RESET]      = FLAG_OPTION("reset", "resets all values to default"),
    [Option_SIGN] =
      {
        .type              = SIMPLE_OPT_STRING_SET,
        .long_name         = "sign",
        .arg_is_required   = true,
        .description       = "sign executable",
        .custom_arg_string = "app|3do",
        .string_set        = g_KEYS
      },
    [Option_END] =
      {
        .type = SIMPLE_OPT_END
      }
  };

// Apply field edits and reset before signing or overriding the workspace.
static
void
_edit_header(void                    *buf_,
             size_t                  *size_,
             const struct simple_opt *options_);

int
main(int    argc_,
     char **argv_)
{
  int rv = 0;
  void *file_buf;
  size_t file_size;
  uint32_t workspace = 0;
  bool workspace_seen = false;
  const struct simple_opt *sign = &g_OPTIONS[Option_SIGN];
  const char *input_file;
  const char *output_file;
  struct simple_opt_result result = simple_opt_parse(argc_, argv_, g_OPTIONS);

  if(result.result_type != SIMPLE_OPT_RESULT_SUCCESS)
    {
      simple_opt_print_error(stderr,80,argv_[0],result);
      exit(EXIT_FAILURE);
    }

  if(g_OPTIONS[Option_CLI_VERSION].was_seen)
    {
      printf("modbin version: %s\n",MODBIN_VERSION);
      exit(EXIT_SUCCESS);
    }

  if(g_OPTIONS[Option_HELP].was_seen || (result.argc < 1))
    {
      simple_opt_print_usage(stdout,
                             80,
                             "modbin",
                             "[options]... <input-file> [<output-file>]",
                             "modbin is used to set 3DO AIF header values and sign executables.",
                             g_OPTIONS);
      exit(EXIT_SUCCESS);
    }

  input_file  = result.argv[0];
  output_file = (result.argc > 1) ? result.argv[1] : NULL;

  file_buf = fileio_read_all(input_file,&file_size);
  if(file_buf == NULL)
    {
      fprintf(stderr,"ERROR: unable to open file - %s\n",input_file);
      exit(EXIT_FAILURE);
    }

  if(!tdo_aif_is_aif(file_buf,file_size))
    {
      fprintf(stderr,"ERROR: does not appear to be a valid AIF file\n");
      exit(EXIT_FAILURE);
    }

  {
    const bool do_compress   = g_OPTIONS[Option_COMPRESS].was_seen;
    const bool do_decompress = g_OPTIONS[Option_DECOMPRESS].was_seen;

    if(do_compress && do_decompress)
      {
        fprintf(stderr,"ERROR: --compress and --decompress are mutually exclusive\n");
        exit(EXIT_FAILURE);
      }

    if(do_decompress || do_compress)
      {
        uint8_t *new_buf  = NULL;
        size_t   new_size = 0;
        bool     changed;

        if(do_decompress)
          rv = tdo_aif_decompress((const uint8_t*)file_buf,file_size,
                                  &new_buf,&new_size);
        else
          {
            TdoAifCompressStatus status;

            status = tdo_aif_compress((const uint8_t*)file_buf,file_size,
                                      &new_buf,&new_size);

            if(status == TdoAifCompressStatus_DECLINED_UNSAFE)
              fprintf(stderr,"WARNING: %s: compression declined (the decompressor "
                             "stub would need more scratch than this image "
                             "provides) - writing the input unchanged\n",input_file);
            else if(status == TdoAifCompressStatus_DECLINED_GROWTH)
              fprintf(stderr,"WARNING: %s: compression declined (the compressed "
                             "image would not be smaller) - writing the input "
                             "unchanged\n",input_file);

            rv = ((status == TdoAifCompressStatus_ERROR) ? -1 : 0);
          }
        if(rv != 0)
          {
            fprintf(stderr,"ERROR: %s failed\n",
                    do_compress ? "compression" : "decompression");
            free(file_buf);
            exit(EXIT_FAILURE);
          }
        // The carried-over signature covers the old bytes. Declined compression
        // and recompressing a compressed image leave those bytes unchanged.
        changed = ((new_size != file_size) || (memcmp(new_buf,file_buf,new_size) != 0));
        free(file_buf);
        file_buf  = new_buf;
        file_size = new_size;

        if(changed && tdo_aif_has_sig(file_buf) && !sign->was_seen)
          fprintf(stderr,"WARNING: %s: the existing signature no longer matches the %s "
                         "image - re-sign it with --sign\n",
                  input_file,
                  do_compress ? "compressed" : "decompressed");
      }
  }

  _edit_header(file_buf, &file_size, g_OPTIONS);
  workspace_seen = g_OPTIONS[Option_WORKSPACE].was_seen;
  if(workspace_seen)
    workspace = g_OPTIONS[Option_WORKSPACE].val.v_unsigned;

  if(sign->was_seen)
    {
      const char *key = sign->string_set[sign->val.v_string_set_idx];

      rv = tdo_aif_sign(&file_buf, &file_size, key, workspace_seen ? &workspace : NULL);
      if(rv == -1)
        goto error;
    }
  else if(workspace_seen)
    tdo_aif_set_workspace(file_buf,workspace);

  tdo_aif_print(stdout,file_buf);

  if(output_file != NULL)
    rv = fileio_write_all(output_file,file_buf,file_size);

 error:
  free(file_buf);

  return ((rv == 0) ? 0 : 1);
}


static
void
_edit_header(void                    *buf_,
             size_t                  *size_,
             const struct simple_opt *options_)
{
  assert(buf_ != NULL);
  assert((size_ != NULL) && (*size_ >= TDO_AIF_HEADER_SIZE));
  assert(options_ != NULL);

  if(options_[Option_DEBUG].was_seen)
    tdo_aif_set_debug(buf_);
  if(options_[Option_NODEBUG].was_seen)
    tdo_aif_set_nodebug(buf_);
  if(options_[Option_REVISION].was_seen)
    tdo_aif_set_revision(buf_, options_[Option_REVISION].val.v_unsigned);
  if(options_[Option_SUBSYSTYPE].was_seen)
    tdo_aif_set_subsystype(buf_, options_[Option_SUBSYSTYPE].val.v_unsigned);
  if(options_[Option_TYPE].was_seen)
    tdo_aif_set_type(buf_, options_[Option_TYPE].val.v_unsigned);
  if(options_[Option_PRI].was_seen)
    tdo_aif_set_priority(buf_, options_[Option_PRI].val.v_unsigned);
  if(options_[Option_VERSION].was_seen)
    tdo_aif_set_version(buf_, options_[Option_VERSION].val.v_unsigned);
  if(options_[Option_FLAGS].was_seen)
    tdo_aif_set_flags(buf_, options_[Option_FLAGS].val.v_unsigned);
  if(options_[Option_OSVERSION].was_seen)
    tdo_aif_set_osversion(buf_, options_[Option_OSVERSION].val.v_unsigned);
  if(options_[Option_OSREVISION].was_seen)
    tdo_aif_set_osrevision(buf_, options_[Option_OSREVISION].val.v_unsigned);
  if(options_[Option_STACK].was_seen)
    tdo_aif_set_stack(buf_, options_[Option_STACK].val.v_unsigned);
  if(options_[Option_FREESPACE].was_seen)
    tdo_aif_set_freespace(buf_, options_[Option_FREESPACE].val.v_unsigned);
  if(options_[Option_MAXUSECS].was_seen)
    tdo_aif_set_maxusecs(buf_, options_[Option_MAXUSECS].val.v_unsigned);
  if(options_[Option_NAME].was_seen)
    tdo_aif_set_name(buf_, options_[Option_NAME].val.v_string);
  if(options_[Option_TIME].was_seen)
    tdo_aif_set_time(buf_);
  if(options_[Option_RESET].was_seen)
    tdo_aif_reset(buf_, size_);
}
