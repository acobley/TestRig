#pragma once

/** If a plug-in crashes, TestRig goes down with it: the plug-in runs in
    TestRig's own process, and there's no safe way to carry on after it has
    written over memory. What TestRig can do is say afterwards which plug-in
    it was and what it was doing.

    While a plug-in is being loaded or tested, TestRig keeps a note of the
    plug-in's name and the stage it's at. If the process then crashes, a
    handler writes that note to stderr and to a small file; the next launch
    reads the file and tells the user. The system's own crash report is kept:
    the handler only writes and then lets the crash carry on as before.

    Plain C++ and the OS, no JUCE: it runs inside a crashing process. */
namespace CrashNote
{
    /** Installs the handler. notePath (UTF-8) is the file written on a crash;
        empty to write only to stderr (the command-line tool). Once, at start. */
    void install (const char* notePath);

    /** What's in play: copied into fixed buffers, safe from any thread. */
    void setPlugin (const char* name);
    void setStage (const char* stage);

    /** Nothing in play: a crash now writes no note. */
    void clear();
}
