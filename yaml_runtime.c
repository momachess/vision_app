#include "yaml_runtime.h"

#include <windows.h>
#include <stdlib.h>
#include <string.h>
#include <ctype.h>

void yaml_trim(char* s)
{
  char* start = s;
  char* end;

  while (isspace((unsigned char)*start)) start++;
  if (*start == 0) {
    *s = '\0';
    return;
  }

  end = start + strlen(start) - 1;
  while (end > start && isspace((unsigned char)*end)) end--;
  end[1] = '\0';

  if (start != s) memmove(s, start, strlen(start) + 1);
}

int yaml_parse_int(const char* s, int* out)
{
  char* end = NULL;
  long v = strtol(s, &end, 10);
  if (end == s) return 0;
  *out = (int)v;
  return 1;
}

int yaml_parse_u32(const char* s, uint32_t* out)
{
  char* end = NULL;
  unsigned long v = strtoul(s, &end, 10);
  if (end == s) return 0;
  *out = (uint32_t)v;
  return 1;
}

void yaml_unquote(char* s)
{
  size_t len = strlen(s);
  if (len >= 2 && ((s[0] == '"' && s[len - 1] == '"') || (s[0] == '\'' && s[len - 1] == '\''))) {
    memmove(s, s + 1, len - 2);
    s[len - 2] = '\0';
  }
}

void yaml_utf8_to_wide(const char* src, wchar_t* dst, size_t dst_count)
{
  if (!dst || dst_count == 0) return;
  if (!src) {
    dst[0] = L'\0';
    return;
  }
  MultiByteToWideChar(CP_UTF8, 0, src, -1, dst, (int)dst_count);
}

void yaml_wide_to_utf8(const wchar_t* src, char* dst, size_t dst_count)
{
  if (!dst || dst_count == 0) return;
  if (!src) {
    dst[0] = '\0';
    return;
  }
  WideCharToMultiByte(CP_UTF8, 0, src, -1, dst, (int)dst_count, NULL, NULL);
}

int yaml_count_indent(const char* s)
{
  int n = 0;
  while (*s == ' ' || *s == '\t') {
    n += (*s == '\t') ? 2 : 1;
    ++s;
  }
  return n;
}

int yaml_parse_key_value(char* s, char** key, char** val)
{
  char* colon = strchr(s, ':');
  if (!colon) return 0;
  *colon = '\0';
  *key = s;
  *val = colon + 1;
  yaml_trim(*key);
  yaml_trim(*val);
  yaml_unquote(*val);
  return 1;
}

