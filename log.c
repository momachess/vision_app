#include "log.h"

#include <windows.h>
#include <stdio.h>
#include <stdarg.h>

void log_info(const wchar_t* msg)
{
  OutputDebugStringW(msg);
  OutputDebugStringW(L"\n");
}

void log_error(const wchar_t* msg)
{
  OutputDebugStringW(L"ERROR: ");
  OutputDebugStringW(msg);
  OutputDebugStringW(L"\n");
}

void log_infof(const wchar_t* fmt, ...)
{
  wchar_t buf[512];
  va_list args;
  va_start(args, fmt);
  _vsnwprintf_s(buf, sizeof(buf) / sizeof(wchar_t), _TRUNCATE, fmt, args);
  va_end(args);
  log_info(buf);
}

void log_errorf(const wchar_t* fmt, ...)
{
  wchar_t buf[512];
  va_list args;
  va_start(args, fmt);
  _vsnwprintf_s(buf, sizeof(buf) / sizeof(wchar_t), _TRUNCATE, fmt, args);
  va_end(args);
  log_error(buf);
}
