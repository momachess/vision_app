#pragma once

#include <stdint.h>
#include <stddef.h>
#include <wchar.h>

void yaml_trim(char* s);
int yaml_parse_int(const char* s, int* out);
int yaml_parse_u32(const char* s, uint32_t* out);
void yaml_unquote(char* s);
void yaml_utf8_to_wide(const char* src, wchar_t* dst, size_t dst_count);
void yaml_wide_to_utf8(const wchar_t* src, char* dst, size_t dst_count);
int yaml_count_indent(const char* s);
int yaml_parse_key_value(char* s, char** key, char** val);

