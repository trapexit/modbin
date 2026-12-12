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

#include "fileio.h"

#include <fcntl.h>
#include <sys/stat.h>
#ifdef _WIN32
#include <io.h>
#include <windows.h>
#else
#include <unistd.h>
#endif

#include <assert.h>
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define MAX_INPUT_BYTES (16L * (1024L * 1024L))

#ifdef _WIN32
#define CREATE_FLAGS (_O_CREAT | _O_EXCL | _O_WRONLY | _O_BINARY)
#define CREATE_MODE (_S_IREAD | _S_IWRITE)
#else
#define CREATE_FLAGS (O_CREAT | O_EXCL | O_WRONLY)
#define CREATE_MODE 0666
#define ACCESS_BITS (S_IRWXU | S_IRWXG | S_IRWXO)
#endif
#define TEMP_SUFFIX ".modbin-XXXXXX"

static
int
_write_output(const char        *path_,
              const struct stat *info_,
              const void        *data_,
              size_t             size_);

static
int
_open_replacement(char             **temporary_,
                  const char        *path_,
                  const struct stat *info_);

static
int
_open_error(const char *path_);

static
int
_write_and_close(FILE       *file_,
                 const char *path_,
                 const void *data_,
                 size_t      size_);

static
int
_replace_file(const char *temporary_,
              const char *path_);

char *
fileio_read_all(const char *filepath_,
                size_t     *size_)
{
  int result;
  FILE *file;
  char *buf;
  size_t size;
  size_t count;
  long length = -1;

  assert(filepath_ != NULL);
  assert(size_ != NULL);
  file = fopen(filepath_,"rb");
  if(file == NULL)
    {
      fprintf(stderr,
              "ERROR: failed to open input file '%s' - %s\n",
              filepath_,
              strerror(errno));
      return NULL;
    }

  result = fseek(file,0,SEEK_END);
  if(result == 0)
    length = ftell(file);
  if(length >= 0)
    result = fseek(file,0,SEEK_SET);
  if((result != 0) || (length < 0))
    {
      fprintf(stderr,"ERROR: failed to seek input file '%s' - %s\n",filepath_,strerror(errno));
      fclose(file);
      return NULL;
    }

  if(length > MAX_INPUT_BYTES)
    {
      fprintf(stderr,
              "ERROR: input file too large and unlikely to be legitimate - '%s'\n",
              filepath_);
      fclose(file);
      return NULL;
    }

  size = (size_t)length;
  buf = malloc(size);
  if(buf == NULL)
    {
      fprintf(stderr,
              "ERROR: failed allocate memory - %s\n",
              strerror(errno));
      fclose(file);
      return NULL;
    }

  count = fread(buf,1,size,file);
  result = fclose(file);
  if(count != size)
    {
      fprintf(stderr,
              "ERROR: failed to read file fully - %zu / %zu bytes - '%s'\n",
              count,
              size,
              filepath_);
      free(buf);
      return NULL;
    }

  if(result != 0)
    {
      fprintf(stderr,"ERROR: failed to close input file '%s' - %s\n",filepath_,strerror(errno));
      free(buf);
      return NULL;
    }

  *size_ = size;
  return buf;
}


int
fileio_write_all(const char   *filepath_,
                 const void   *data_,
                 const size_t  size_)
{
  int result;
  const char *path = filepath_;
  struct stat info;
#ifdef _WIN32
  DWORD attributes;
#else
  char *resolved = NULL;
#endif

  assert(filepath_ != NULL);
  assert(data_ != NULL);
#ifdef _WIN32
  // Do not replace a link itself when its target cannot be resolved safely.
  attributes = GetFileAttributesA(filepath_);
  if((attributes != INVALID_FILE_ATTRIBUTES) && ((attributes & FILE_ATTRIBUTE_REPARSE_POINT) != 0))
    {
      fprintf(stderr,"ERROR: cannot replace output reparse point '%s'\n",filepath_);
      return -1;
    }

  result = stat(filepath_,&info);
#else
  result = lstat(filepath_,&info);
  if((result == 0) && S_ISLNK(info.st_mode))
    {
      resolved = realpath(filepath_,NULL);
      if(resolved == NULL)
        {
          fprintf(stderr,"ERROR: cannot resolve output '%s' - %s\n",filepath_,strerror(errno));
          return -1;
        }

      path = resolved;
      result = stat(path,&info);
    }
#endif

  if((result != 0) && (errno != ENOENT))
    result = _open_error(path);
  else
    result = _write_output(path,(result == 0) ? &info : NULL,data_,size_);
#ifndef _WIN32
  free(resolved);
#endif
  return result;
}


static
int
_write_output(const char        *path_,
              const struct stat *info_,
              const void        *data_,
              size_t             size_)
{
  int fd;
  int result;
  FILE *file;
  char *temporary = NULL;

  if((info_ != NULL) && !S_ISREG(info_->st_mode))
    {
      // Devices and pipes are streams, never rename targets.
      file = fopen(path_,"wb");
      return _write_and_close(file,path_,data_,size_);
    }

  // Exclusive creation never truncates a destination that just appeared.
  if(info_ == NULL)
    fd = open(path_,CREATE_FLAGS,CREATE_MODE);
  else
    fd = _open_replacement(&temporary,path_,info_);
  if(fd < 0)
    {
      result = _open_error(path_);
      free(temporary);
      return result;
    }

  file = fdopen(fd,"wb");
  if(file == NULL)
    {
      result = _open_error(path_);
      close(fd);
    }
  else
    {
      result = _write_and_close(file,path_,data_,size_);
    }

  if((result == 0) && (temporary != NULL))
    result = _replace_file(temporary,path_);
  if(result != 0)
    {
      const char *partial = (temporary == NULL) ? path_ : temporary;

      if(remove(partial) != 0)
        fprintf(stderr,"ERROR: cannot remove '%s' - %s\n",partial,strerror(errno));
    }

  free(temporary);
  return result;
}


static
int
_open_replacement(char             **temporary_,
                  const char        *path_,
                  const struct stat *info_)
{
  char *name;
#ifdef _WIN32
  int result;
  size_t prefix = strlen(path_);
#else
  int fd;
  const char *slash = strrchr(path_,'/');
  size_t prefix = (slash == NULL) ? 0 : (size_t)((slash - path_) + 1);

  if(access(path_,W_OK) != 0)
    return -1;
#endif

  name = malloc((prefix + sizeof(TEMP_SUFFIX)));
  if(name == NULL)
    return -1;
  *temporary_ = name;
  memcpy(name,path_,prefix);
  memcpy((name + prefix),TEMP_SUFFIX,sizeof(TEMP_SUFFIX));
#ifdef _WIN32
  result = _mktemp_s(name,(prefix + sizeof(TEMP_SUFFIX)));
  if(result != 0)
    return -1;
  return open(name,CREATE_FLAGS,CREATE_MODE);
#else
  fd = mkstemp(name);
  if(fd < 0)
    return -1;
  if(fchmod(fd,(info_->st_mode & ACCESS_BITS)) != 0)
    {
      int error = errno;

      close(fd);
      if(remove(name) != 0)
        fprintf(stderr,"ERROR: cannot remove '%s' - %s\n",name,strerror(errno));
      errno = error;
      return -1;
    }

  return fd;
#endif
}


static
int
_open_error(const char *path_)
{
  fprintf(stderr,"ERROR: failed to open output file '%s' - %s\n",path_,strerror(errno));
  return -1;
}


static
int
_write_and_close(FILE       *file_,
                 const char *path_,
                 const void *data_,
                 size_t      size_)
{
  size_t written;
  int result;
  int stream_error;

  if(file_ == NULL)
    return _open_error(path_);

  written = fwrite(data_,1,size_,file_);
  stream_error = ferror(file_);
  result = fclose(file_);
  if((written != size_) || (stream_error != 0))
    {
      fprintf(stderr,"ERROR: failed write to '%s' - %zu / %zu bytes\n",path_,written,size_);
      return -1;
    }

  if(result != 0)
    {
      fprintf(stderr,"ERROR: failed to close output file '%s' - %s\n",path_,strerror(errno));
      return -1;
    }

  return 0;
}


static
int
_replace_file(const char *temporary_,
              const char *path_)
{
#ifdef _WIN32
  if(!MoveFileExA(temporary_,path_,MOVEFILE_REPLACE_EXISTING))
    {
      fprintf(stderr,"ERROR: failed to replace '%s' - Windows error %lu\n",path_,GetLastError());
      return -1;
    }
#else
  if(rename(temporary_,path_) != 0)
    {
      fprintf(stderr,"ERROR: failed to replace '%s' - %s\n",path_,strerror(errno));
      return -1;
    }
#endif
  return 0;
}
