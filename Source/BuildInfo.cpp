#include "BuildInfo.h"
#include "TestRigGitVersion.h"   // generated: TESTRIG_GIT_COMMIT, _BRANCH, _DIRTY

using namespace juce;

namespace BuildInfo
{
    String version()  { return TESTRIG_VERSION; }

    String build()
    {
        const String commit (TESTRIG_GIT_COMMIT), branch (TESTRIG_GIT_BRANCH);
        if (commit.isEmpty())
            return "not built from git";
        String b = "commit " + commit;
        if (branch.isNotEmpty() && branch != "HEAD")
            b << " on " << branch;
        if (TESTRIG_GIT_DIRTY)
            b << " + local changes";
        return b;
    }

    // This file includes the generated header, so it is recompiled whenever
    // the commit changes: __DATE__ is the date of the build that took it in.
    String compiled() { return String (__DATE__) + " " + String (__TIME__); }

    String platform()
    {
        String arch =
           #if JUCE_ARM && JUCE_64BIT
            "arm64";
           #elif JUCE_ARM
            "arm";
           #elif JUCE_INTEL && JUCE_64BIT
            "x86-64";
           #else
            "x86";
           #endif
        // JUCE says "Mac OSX 26.2"
        return SystemStats::getOperatingSystemName().replace ("Mac OSX", "macOS") + ", " + arch;
    }

    String juce()     { return SystemStats::getJUCEVersion(); }

    String formats()
    {
       #if JUCE_MAC
        return "VST3 and Audio Units";
       #else
        return "VST3";
       #endif
    }

    String authors()  { return "Andy Cobley and Claude"; }

    String oneLine()
    {
        return "TestRig " + version() + " (" + build() + "), compiled " + compiled()
             + ", " + platform() + ", " + juce();
    }
}
