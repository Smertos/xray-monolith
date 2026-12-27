enum { ExceptionContinueExecution, ExceptionContinueSearch, ExceptionNestedException, ExceptionCollidedUnwind }; typedef int EXCEPTION_DISPOSITION;
#define EXCEPTION_UNWINDING 2
#define EXCEPTION_EXIT_UNWIND 4
#define EXCEPTION_TARGET_UNWIND 0x20
#define EXCEPTION_COLLIDED_UNWIND 0x40
#define IS_UNWINDING(f) (((f) & 0x66) != 0)
#define IS_TARGET_UNWIND(f) (((f) & EXCEPTION_TARGET_UNWIND) != 0)
#define CONTEXT_CONTROL 0x100001
#define CONTEXT_INTEGER 0x100002
#define CONTEXT_FLOATING_POINT 0x100008
#define CONTEXT_FULL 0x10000b
#define EXCEPTION_NONCONTINUABLE 1
#define EXCEPTION_MAXIMUM_PARAMETERS 15
#define EXCEPTION_CONTINUE_SEARCH 0
#define EXCEPTION_EXECUTE_HANDLER 1
#define EXCEPTION_CONTINUE_EXECUTION (-1)
#define UNWIND_HISTORY_TABLE_SIZE 12
#define UNW_FLAG_EHANDLER 1
#define UNW_FLAG_UHANDLER 2
typedef struct _EXCEPTION_RECORD { DWORD ExceptionCode, ExceptionFlags; struct _EXCEPTION_RECORD* ExceptionRecord; PVOID ExceptionAddress; DWORD NumberParameters; ULONG_PTR ExceptionInformation[EXCEPTION_MAXIMUM_PARAMETERS]; } EXCEPTION_RECORD, *PEXCEPTION_RECORD;
typedef struct DECLSPEC_ALIGN(16) { ULONGLONG Low; LONGLONG High; } M128A, *PM128A;
typedef struct DECLSPEC_ALIGN(16) { WORD ControlWord, StatusWord; BYTE TagWord, Reserved1; WORD ErrorOpcode; DWORD ErrorOffset; WORD ErrorSelector, Reserved2; DWORD DataOffset; WORD DataSelector, Reserved3; DWORD MxCsr, MxCsr_Mask; M128A FloatRegisters[8]; M128A XmmRegisters[16]; BYTE Reserved4[96]; } XMM_SAVE_AREA32;
typedef struct DECLSPEC_ALIGN(16) _CONTEXT {
  DWORD64 P1Home, P2Home, P3Home, P4Home, P5Home, P6Home; DWORD ContextFlags, MxCsr; WORD SegCs, SegDs, SegEs, SegFs, SegGs, SegSs; DWORD EFlags; DWORD64 Dr0, Dr1, Dr2, Dr3, Dr6, Dr7;
  DWORD64 Rax, Rcx, Rdx, Rbx, Rsp, Rbp, Rsi, Rdi, R8, R9, R10, R11, R12, R13, R14, R15, Rip;
  union { XMM_SAVE_AREA32 FltSave; struct { M128A Header[2], Legacy[8], Xmm0, Xmm1, Xmm2, Xmm3, Xmm4, Xmm5, Xmm6, Xmm7, Xmm8, Xmm9, Xmm10, Xmm11, Xmm12, Xmm13, Xmm14, Xmm15; }; };
  M128A VectorRegister[26]; DWORD64 VectorControl, DebugControl, LastBranchToRip, LastBranchFromRip, LastExceptionToRip, LastExceptionFromRip;
} CONTEXT, *PCONTEXT;
typedef struct { DWORD BeginAddress, EndAddress, UnwindData; } RUNTIME_FUNCTION, *PRUNTIME_FUNCTION;
typedef struct { DWORD64 ImageBase; PRUNTIME_FUNCTION FunctionEntry; } UNWIND_HISTORY_TABLE_ENTRY;
typedef struct { DWORD Count; BYTE LocalHint, GlobalHint, Search, Once; DWORD64 LowAddress, HighAddress; UNWIND_HISTORY_TABLE_ENTRY Entry[UNWIND_HISTORY_TABLE_SIZE]; } UNWIND_HISTORY_TABLE, *PUNWIND_HISTORY_TABLE;
typedef struct { PM128A FloatingContext[16]; PDWORD64 IntegerContext[16]; } KNONVOLATILE_CONTEXT_POINTERS, *PKNONVOLATILE_CONTEXT_POINTERS;
typedef EXCEPTION_DISPOSITION EXCEPTION_ROUTINE(PEXCEPTION_RECORD, PVOID, PCONTEXT, PVOID); typedef EXCEPTION_ROUTINE* PEXCEPTION_ROUTINE;
typedef struct { DWORD64 ControlPc, ImageBase; PRUNTIME_FUNCTION FunctionEntry; DWORD64 EstablisherFrame, TargetIp; PCONTEXT ContextRecord; PEXCEPTION_ROUTINE LanguageHandler; PVOID HandlerData; PUNWIND_HISTORY_TABLE HistoryTable; DWORD ScopeIndex, Fill0; } DISPATCHER_CONTEXT, *PDISPATCHER_CONTEXT;
typedef struct _EXCEPTION_POINTERS { PEXCEPTION_RECORD ExceptionRecord; PCONTEXT ContextRecord; } EXCEPTION_POINTERS, *PEXCEPTION_POINTERS;
typedef LONG (*PVECTORED_EXCEPTION_HANDLER)(PEXCEPTION_POINTERS); typedef LONG (*LPTOP_LEVEL_EXCEPTION_FILTER)(PEXCEPTION_POINTERS);
