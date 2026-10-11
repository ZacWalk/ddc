/* The part of DbgHelp a crash reporter needs: symbols, stack walks and
   minidumps. Including it links dbghelp.lib. */
#ifndef _DDC_DBGHELP_H
#define _DDC_DBGHELP_H
#include <windows.h>
#pragma comment(lib, "dbghelp")

#pragma pack(push, 8)
typedef enum { AddrMode1616, AddrMode1632, AddrModeReal, AddrModeFlat } ADDRESS_MODE;
typedef struct _tagADDRESS64 { DWORD64 Offset; WORD Segment; ADDRESS_MODE Mode; } ADDRESS64, *LPADDRESS64;
typedef struct _KDHELP64
{
	DWORD64 Thread;
	DWORD ThCallbackStack;
	DWORD ThCallbackBStore;
	DWORD NextCallback;
	DWORD FramePointer;
	DWORD64 KiCallUserMode;
	DWORD64 KeUserCallbackDispatcher;
	DWORD64 SystemRangeStart;
	DWORD64 KiUserExceptionDispatcher;
	DWORD64 StackBase;
	DWORD64 StackLimit;
	DWORD BuildVersion;
	DWORD RetpolineStubFunctionTableSize;
	DWORD64 RetpolineStubFunctionTable;
	DWORD RetpolineStubOffset;
	DWORD RetpolineStubSize;
	DWORD64 Reserved0[2];
} KDHELP64, *PKDHELP64;
typedef struct _tagSTACKFRAME64
{
	ADDRESS64 AddrPC;
	ADDRESS64 AddrReturn;
	ADDRESS64 AddrFrame;
	ADDRESS64 AddrStack;
	ADDRESS64 AddrBStore;
	PVOID FuncTableEntry;
	DWORD64 Params[4];
	BOOL Far;
	BOOL Virtual;
	DWORD64 Reserved[3];
	KDHELP64 KdHelp;
} STACKFRAME64, *LPSTACKFRAME64;
typedef enum { SymNone, SymCoff, SymCv, SymPdb, SymExport, SymDeferred, SymSym, SymDia, SymVirtual, NumSymTypes } SYM_TYPE;
typedef struct _IMAGEHLP_MODULEW64
{
	DWORD SizeOfStruct;
	DWORD64 BaseOfImage;
	DWORD ImageSize;
	DWORD TimeDateStamp;
	DWORD CheckSum;
	DWORD NumSyms;
	SYM_TYPE SymType;
	WCHAR ModuleName[32];
	WCHAR ImageName[256];
	WCHAR LoadedImageName[256];
	WCHAR LoadedPdbName[256];
	DWORD CVSig;
	WCHAR CVData[MAX_PATH * 3];
	DWORD PdbSig;
	GUID PdbSig70;
	DWORD PdbAge;
	BOOL PdbUnmatched;
	BOOL DbgUnmatched;
	BOOL LineNumbers;
	BOOL GlobalSymbols;
	BOOL TypeInfo;
	BOOL SourceIndexed;
	BOOL Publics;
	DWORD MachineType;
	DWORD Reserved;
} IMAGEHLP_MODULEW64, *PIMAGEHLP_MODULEW64;
typedef struct _SYMBOL_INFOW
{
	ULONG SizeOfStruct;
	ULONG TypeIndex;
	ULONG64 Reserved[2];
	ULONG Index;
	ULONG Size;
	ULONG64 ModBase;
	ULONG Flags;
	ULONG64 Value;
	ULONG64 Address;
	ULONG Register;
	ULONG Scope;
	ULONG Tag;
	ULONG NameLen;
	ULONG MaxNameLen;
	WCHAR Name[1];
} SYMBOL_INFOW, *PSYMBOL_INFOW;
typedef struct _IMAGEHLP_LINEW64
{
	DWORD SizeOfStruct;
	PVOID Key;
	DWORD LineNumber;
	PWSTR FileName;
	DWORD64 Address;
} IMAGEHLP_LINEW64, *PIMAGEHLP_LINEW64;
#pragma pack(pop)

#pragma pack(push, 4)
typedef struct _MINIDUMP_EXCEPTION_INFORMATION
{
	DWORD ThreadId;
	PEXCEPTION_POINTERS ExceptionPointers;
	BOOL ClientPointers;
} MINIDUMP_EXCEPTION_INFORMATION, *PMINIDUMP_EXCEPTION_INFORMATION;
#pragma pack(pop)
typedef enum _MINIDUMP_TYPE
{
	MiniDumpNormal = 0,
	MiniDumpWithDataSegs = 1,
	MiniDumpWithFullMemory = 2,
	MiniDumpWithHandleData = 4,
	MiniDumpWithUnloadedModules = 0x20,
	MiniDumpWithIndirectlyReferencedMemory = 0x40,
	MiniDumpWithThreadInfo = 0x1000
} MINIDUMP_TYPE;

#define SYMOPT_UNDNAME 0x00000002
#define SYMOPT_DEFERRED_LOADS 0x00000004
#define SYMOPT_LOAD_LINES 0x00000010
#define SYMOPT_FAIL_CRITICAL_ERRORS 0x00000200
#define SYMOPT_NO_PROMPTS 0x00080000

typedef BOOL (*PREAD_PROCESS_MEMORY_ROUTINE64)(HANDLE, DWORD64, PVOID, DWORD, LPDWORD);
typedef PVOID (*PFUNCTION_TABLE_ACCESS_ROUTINE64)(HANDLE, DWORD64);
typedef DWORD64 (*PGET_MODULE_BASE_ROUTINE64)(HANDLE, DWORD64);
typedef DWORD64 (*PTRANSLATE_ADDRESS_ROUTINE64)(HANDLE, HANDLE, LPADDRESS64);
BOOL StackWalk64(DWORD machine, HANDLE process, HANDLE thread, LPSTACKFRAME64 frame, PVOID context,
                 PREAD_PROCESS_MEMORY_ROUTINE64 read, PFUNCTION_TABLE_ACCESS_ROUTINE64 table,
                 PGET_MODULE_BASE_ROUTINE64 base, PTRANSLATE_ADDRESS_ROUTINE64 translate);
PVOID SymFunctionTableAccess64(HANDLE process, DWORD64 address);
DWORD64 SymGetModuleBase64(HANDLE process, DWORD64 address);
DWORD SymSetOptions(DWORD options);
DWORD SymGetOptions(void);
BOOL SymInitializeW(HANDLE process, PCWSTR search_path, BOOL invade);
BOOL SymCleanup(HANDLE process);
BOOL SymRefreshModuleList(HANDLE process);
BOOL SymFromAddrW(HANDLE process, DWORD64 address, PDWORD64 displacement, PSYMBOL_INFOW symbol);
BOOL SymGetLineFromAddrW64(HANDLE process, DWORD64 address, PDWORD displacement, PIMAGEHLP_LINEW64 line);
BOOL SymGetModuleInfoW64(HANDLE process, DWORD64 address, PIMAGEHLP_MODULEW64 module);
BOOL MiniDumpWriteDump(HANDLE process, DWORD id, HANDLE file, MINIDUMP_TYPE type,
                       PMINIDUMP_EXCEPTION_INFORMATION exception, void* user_streams, void* callback);
#endif
