#include "CrashNote.h"

#include <atomic>
#include <cstring>
#include <initializer_list>

#if defined (_WIN32)
 #ifndef NOMINMAX
  #define NOMINMAX
 #endif
 #ifndef WIN32_LEAN_AND_MEAN
  #define WIN32_LEAN_AND_MEAN
 #endif
 #include <windows.h>
#else
 #include <csignal>
 #include <fcntl.h>
 #include <unistd.h>
#endif

namespace
{
    constexpr size_t textSize = 512;

    char notePath[2048] {};
    char pluginName[textSize] {};
    char stageText[textSize] {};
    std::atomic<bool> armed { false };

    void copyText (char* dest, const char* src)
    {
        if (src == nullptr) src = "";
        size_t i = 0;
        for (; i + 1 < textSize && src[i] != 0; ++i)
            dest[i] = src[i];
        dest[i] = 0;
    }

    // Only what's safe in a crashing process: fixed buffers, raw writes
    void buildNote (char* out, size_t outSize, size_t& len)
    {
        len = 0;
        auto add = [&] (const char* s)
        {
            for (; *s != 0 && len + 1 < outSize; ++s)
                out[len++] = *s;
        };
        add (pluginName);
        add ("\n");
        add (stageText);
        add ("\n");
        out[len] = 0;
    }

   #if defined (_WIN32)
    LPTOP_LEVEL_EXCEPTION_FILTER previousFilter = nullptr;

    void writeNote()
    {
        char note[textSize * 2 + 4];
        size_t len = 0;
        buildNote (note, sizeof (note), len);

        DWORD written = 0;
        if (HANDLE err = GetStdHandle (STD_ERROR_HANDLE); err != nullptr && err != INVALID_HANDLE_VALUE)
        {
            static const char head[] = "\nTestRig: the plug-in crashed. Plug-in and stage:\n";
            WriteFile (err, head, (DWORD) (sizeof (head) - 1), &written, nullptr);
            WriteFile (err, note, (DWORD) len, &written, nullptr);
        }

        if (notePath[0] != 0)
        {
            wchar_t wide[2048];
            if (MultiByteToWideChar (CP_UTF8, 0, notePath, -1, wide, 2048) > 0)
            {
                HANDLE f = CreateFileW (wide, GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
                if (f != INVALID_HANDLE_VALUE)
                {
                    WriteFile (f, note, (DWORD) len, &written, nullptr);
                    CloseHandle (f);
                }
            }
        }
    }

    LONG WINAPI onCrash (EXCEPTION_POINTERS* ep)
    {
        if (armed.exchange (false))
            writeNote();
        // carry on as if we weren't here: Windows Error Reporting still runs
        return previousFilter != nullptr ? previousFilter (ep) : EXCEPTION_CONTINUE_SEARCH;
    }
   #else
    void writeAll (int fd, const char* p, size_t n)
    {
        while (n > 0)
        {
            const auto w = ::write (fd, p, n);
            if (w <= 0) return;
            p += w;
            n -= (size_t) w;
        }
    }

    void writeNote()
    {
        char note[textSize * 2 + 4];
        size_t len = 0;
        buildNote (note, sizeof (note), len);

        static const char head[] = "\nTestRig: the plug-in crashed. Plug-in and stage:\n";
        writeAll (STDERR_FILENO, head, sizeof (head) - 1);
        writeAll (STDERR_FILENO, note, len);

        if (notePath[0] != 0)
        {
            const int fd = ::open (notePath, O_WRONLY | O_CREAT | O_TRUNC, 0644);
            if (fd >= 0)
            {
                writeAll (fd, note, len);
                ::close (fd);
            }
        }
    }

    void onCrash (int sig)
    {
        if (armed.exchange (false))
            writeNote();

        // SA_RESETHAND has put the default action back. A fault (SEGV, BUS,
        // ILL, FPE) happens again as this returns, and the system reports it
        // as it would have; anything raised (ABRT) is raised again.
        if (sig == SIGABRT)
            ::raise (sig);
    }
   #endif
}

namespace CrashNote
{
    void install (const char* path)
    {
        size_t i = 0;
        if (path != nullptr)
            for (; i + 1 < sizeof (notePath) && path[i] != 0; ++i)
                notePath[i] = path[i];
        notePath[i] = 0;

       #if defined (_WIN32)
        previousFilter = SetUnhandledExceptionFilter (onCrash);
       #else
        struct sigaction sa;
        std::memset (&sa, 0, sizeof (sa));
        sa.sa_handler = onCrash;
        sa.sa_flags = SA_RESETHAND | SA_NODEFER;
        sigemptyset (&sa.sa_mask);
        for (int sig : { SIGSEGV, SIGBUS, SIGILL, SIGFPE, SIGABRT })
            sigaction (sig, &sa, nullptr);
       #endif
    }

    void setPlugin (const char* name)
    {
        copyText (pluginName, name);
        copyText (stageText, "");
        armed = true;
    }

    void setStage (const char* stage)
    {
        copyText (stageText, stage);
    }

    void clear()
    {
        armed = false;
    }
}
