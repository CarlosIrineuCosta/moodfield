#include "CrashRecord.h"

#define NOMINMAX
#include <windows.h>
#include <dbghelp.h>
#include <psapi.h>

using namespace juce;

// The program can be broken when these are used, so they are ready before.
static wchar_t dumpPath[1024], exitPath[1024];
static std::atomic<bool> armed { false };
static File marker;

static void write (HANDLE file, const char* text)
{
    DWORD written = 0;
    WriteFile (file, text, (DWORD) std::strlen (text), &written, nullptr);
}

static LONG WINAPI onCrash (EXCEPTION_POINTERS* details)
{
    if (armed.exchange (false))
        if (const auto file = CreateFileW (dumpPath, GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr); file != INVALID_HANDLE_VALUE)
        {
            MINIDUMP_EXCEPTION_INFORMATION info { GetCurrentThreadId(), details, FALSE };
            MiniDumpWriteDump (GetCurrentProcess(), GetCurrentProcessId(), file,
                               (MINIDUMP_TYPE) (MiniDumpWithThreadInfo | MiniDumpWithUnloadedModules), &info, nullptr, nullptr);
            CloseHandle (file);
        }
    return EXCEPTION_CONTINUE_SEARCH;
}

/** Windows calls this when any module ends the program with exit. A plugin has its own C library,
    so atexit would not see it. */
static void NTAPI onProcessEnd (PVOID, DWORD reason, PVOID)
{
    if (reason != DLL_PROCESS_DETACH || ! armed.exchange (false))
        return;
    const auto file = CreateFileW (exitPath, GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (file == INVALID_HANDLE_VALUE)
        return;
    write (file, "A module ended the program with exit. The callers, newest first:\r\n");
    void* frames[48];
    const auto count = CaptureStackBackTrace (0, 48, frames, nullptr);
    for (int i = 0; i < count; ++i)
    {
        HMODULE module = nullptr;
        char name[MAX_PATH] = "unknown", line[MAX_PATH + 64];
        if (GetModuleHandleExW (GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT, (LPCWSTR) frames[i], &module))
            GetModuleFileNameA (module, name, MAX_PATH);
        const auto* last = std::strrchr (name, '\\');
        wsprintfA (line, "%s +0x%x\r\n", last != nullptr ? last + 1 : name, (unsigned int) ((char*) frames[i] - (char*) module));
        write (file, line);
    }
    CloseHandle (file);
}

#pragma comment (linker, "/INCLUDE:_tls_used")
#pragma comment (linker, "/INCLUDE:moodfieldProcessEnd")
#pragma const_seg (".CRT$XLY")
extern "C" const PIMAGE_TLS_CALLBACK moodfieldProcessEnd = onProcessEnd;
#pragma const_seg()

void CrashRecord::start (const File& folder)
{
    marker = folder.getChildFile ("running.txt");
    if (marker.existsAsFile())
    {
        const auto stamp = marker.loadFileAsString().trim();
        const auto dump = folder.getChildFile ("crash-" + stamp + ".dmp"), ended = folder.getChildFile ("exit-" + stamp + ".txt");
        Logger::writeToLog ("The last run did not close normally. "
                            + (dump.existsAsFile()    ? "It crashed: " + dump.getFileName()
                               : ended.existsAsFile() ? "A module ended it: " + ended.getFileName()
                                                      : String ("It left no record, so something stopped it from outside, or a plugin stopped it at once.")));
    }

    // Keep the newest records only.
    for (const auto* pattern : { "crash-*.dmp", "exit-*.txt" })
    {
        auto old = folder.findChildFiles (File::findFiles, false, pattern);
        old.sort();
        for (int i = 0; i < old.size() - 9; ++i)
            old[i].deleteFile();
    }

    const auto stamp = Time::getCurrentTime().formatted ("%Y-%m-%d-%H.%M.%S");
    folder.getChildFile ("crash-" + stamp + ".dmp").getFullPathName().copyToUTF16 (dumpPath, sizeof (dumpPath));
    folder.getChildFile ("exit-" + stamp + ".txt").getFullPathName().copyToUTF16 (exitPath, sizeof (exitPath));
    marker.replaceWithText (stamp);

    ULONG spare = 65536; // Room to write the dump after a stack overflow.
    SetThreadStackGuarantee (&spare);
    SetUnhandledExceptionFilter (onCrash);
    armed = true;
}

void CrashRecord::finish()
{
    armed = false;
    marker.deleteFile();
}

void CrashRecord::logMemory()
{
    PROCESS_MEMORY_COUNTERS_EX memory {};
    if (GetProcessMemoryInfo (GetCurrentProcess(), (PROCESS_MEMORY_COUNTERS*) &memory, sizeof (memory)))
        Logger::writeToLog (Time::getCurrentTime().formatted ("%H:%M") + " memory " + String ((int64) (memory.PrivateUsage >> 20)) + " MB");
}

void CrashRecord::fail (const String& how)
{
    if (how == "exit")
        ExitProcess (255);
    volatile int* nowhere = nullptr;
    *nowhere = 1;
}
