#pragma once

#if defined(WIN32)
#include <windows.h>      // BOOL, BYTE, HANDLE, TCHAR
#else
#include <stdint.h>
#include <unistd.h>
typedef int BOOL;
typedef unsigned char BYTE;
typedef int HANDLE;       // 以 fd 代替
#ifndef TRUE
#define TRUE 1
#define FALSE 0
#endif
#endif

#define RETRY_TIMES  1
#define RETRY_DELAY  1000

typedef bool (*FuncPtrCOMStringCB)(char* COMStr);

BOOL DeviceConnect(FuncPtrCOMStringCB foundCB, int nPortNumber = -1, int iRetryTimes = RETRY_TIMES);
void DeviceClose();
int  _WriteCOMPort(int numWrite, BYTE* data, bool synchronous = true);
int  _ReadCOMPort(int numRead, BYTE* buf);
