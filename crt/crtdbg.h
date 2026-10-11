/* The debug heap and its reports belong to the debug C library. ddc links the
   release one, where these do nothing, as in Microsoft's header without _DEBUG. */
#ifndef _DDC_CRTDBG_H
#define _DDC_CRTDBG_H
#include <stddef.h>
typedef void* _HFILE;
typedef int (*_CRT_REPORT_HOOK)(int, char*, int*);
typedef int (*_CRT_REPORT_HOOKW)(int, wchar_t*, int*);
#define _CRT_WARN 0
#define _CRT_ERROR 1
#define _CRT_ASSERT 2
#define _CRTDBG_MODE_FILE 1
#define _CRTDBG_MODE_DEBUG 2
#define _CRTDBG_MODE_WNDW 4
#define _CRTDBG_FILE_STDOUT ((_HFILE)-4)
#define _CRTDBG_FILE_STDERR ((_HFILE)-5)
#define _CRT_RPTHOOK_INSTALL 0
#define _CRT_RPTHOOK_REMOVE 1
#define _CrtSetReportMode(type, mode) ((int)0)
#define _CrtSetReportFile(type, file) ((_HFILE)0)
#define _CrtSetReportHook(hook) ((_CRT_REPORT_HOOK)0)
#define _CrtSetReportHook2(mode, hook) ((int)0)
#define _CrtSetReportHookW2(mode, hook) ((int)0)
#define _CrtSetDbgFlag(flag) ((int)0)
#define _CrtDumpMemoryLeaks() ((int)0)
#define _ASSERTE(condition) ((void)0)
#endif
