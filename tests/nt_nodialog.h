/*
 * Keep test programs non-interactive on Windows.
 *
 * MSVC's debug C runtime reports abort(), failed CRT assertions and invalid
 * parameter errors in a modal dialog box, which blocks an unattended test
 * run indefinitely. Route all such reports to stderr instead. Test-only:
 * the library itself never changes process-wide CRT settings.
 */
#ifndef NT_NODIALOG_H
#define NT_NODIALOG_H

#if defined(_MSC_VER)
#  include <crtdbg.h>
#  include <stdlib.h>
#  if defined(_WIN32)
#    ifndef WIN32_LEAN_AND_MEAN
#      define WIN32_LEAN_AND_MEAN
#    endif
#    include <windows.h>
#  endif
#endif

static inline void nt_disable_crash_dialogs(void)
{
#if defined(_MSC_VER)
    /* Windows Error Reporting "program has stopped working" dialog. */
    SetErrorMode(SEM_FAILCRITICALERRORS | SEM_NOGPFAULTERRORBOX);
    /* abort(): no message box and no fault report (still exits with code 3). */
    _set_abort_behavior(0, _WRITE_ABORT_MSG | _CALL_REPORTFAULT);
    /* Debug CRT reports (_ASSERT, _RPT, invalid parameters) go to stderr.
     * These are no-ops in release builds. */
    _CrtSetReportMode(_CRT_WARN, _CRTDBG_MODE_FILE);
    _CrtSetReportFile(_CRT_WARN, _CRTDBG_FILE_STDERR);
    _CrtSetReportMode(_CRT_ERROR, _CRTDBG_MODE_FILE);
    _CrtSetReportFile(_CRT_ERROR, _CRTDBG_FILE_STDERR);
    _CrtSetReportMode(_CRT_ASSERT, _CRTDBG_MODE_FILE);
    _CrtSetReportFile(_CRT_ASSERT, _CRTDBG_FILE_STDERR);
#endif
}

#endif /* NT_NODIALOG_H */
