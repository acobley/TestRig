#include "MachineInfo.h"
#include "BuildInfo.h"

#if JUCE_MAC
 #include <IOKit/IOKitLib.h>
 #include <sys/sysctl.h>
#endif

using namespace juce;

namespace
{
   #if JUCE_MAC
    /** "MacBook Pro (14-inch, Nov 2024)": Apple Silicon Macs carry their
        marketing name in the device tree. Empty on an Intel Mac. */
    String macProductName()
    {
        String name;
        // MACH_PORT_NULL is the default port (its named constant needs macOS 12)
        const auto entry = IORegistryEntryFromPath (MACH_PORT_NULL, "IODeviceTree:/product");
        if (entry == MACH_PORT_NULL) return name;
        if (auto value = IORegistryEntryCreateCFProperty (entry, CFSTR ("product-name"), kCFAllocatorDefault, 0))
        {
            if (CFGetTypeID (value) == CFDataGetTypeID())
            {
                const auto data = (CFDataRef) value;
                name = String::fromUTF8 (reinterpret_cast<const char*> (CFDataGetBytePtr (data)), (int) CFDataGetLength (data)).trim();
            }
            CFRelease (value);
        }
        IOObjectRelease (entry);
        return name;
    }

    bool translatedByRosetta()
    {
        int translated = 0;
        size_t size = sizeof (translated);
        return sysctlbyname ("sysctl.proc_translated", &translated, &size, nullptr, 0) == 0 && translated == 1;
    }
   #elif JUCE_WINDOWS
    String registry (const String& path)
    {
        return WindowsRegistry::getValue ("HKEY_LOCAL_MACHINE\\" + path, {}, WindowsRegistry::WoW64_64bit).trim();
    }
   #endif

    String osName()
    {
       #if JUCE_WINDOWS
        const String key ("SOFTWARE\\Microsoft\\Windows NT\\CurrentVersion\\");
        // JUCE calls a Windows Server "Windows 10" or "11"; ProductName is
        // right for a server, but says "Windows 10" on Windows 11
        const bool server = registry (key + "InstallationType").containsIgnoreCase ("Server");
        const auto product = registry (key + "ProductName");
        String s = server && product.isNotEmpty() ? product : SystemStats::getOperatingSystemName();
        const auto release = registry (key + "DisplayVersion"), build = registry (key + "CurrentBuild"), update = registry (key + "UBR");
        if (release.isNotEmpty()) s << " " << release;
        if (build.isNotEmpty()) s << " (build " << build << (update.isNotEmpty() ? "." + update : String()) << ")";
        return s;
       #else
        // JUCE says "Mac OSX 26.2"
        return SystemStats::getOperatingSystemName().replace ("Mac OSX", "macOS");
       #endif
    }

    String machineType()
    {
       #if JUCE_MAC
        StringArray s { macProductName(), SystemStats::getDeviceDescription().trim() };   // the latter: "Mac16,1"
        s.removeEmptyStrings();
        return s.joinIntoString (", ");
       #elif JUCE_WINDOWS
        const String key ("HARDWARE\\DESCRIPTION\\System\\BIOS\\");
        const auto system = MachineInfo::pcModel (registry (key + "SystemManufacturer"), registry (key + "SystemProductName"), registry (key + "SystemVersion"));
        if (system.isNotEmpty()) return system;
        // a self-built PC: its motherboard says more
        const auto board = MachineInfo::pcModel (registry (key + "BaseBoardManufacturer"), registry (key + "BaseBoardProduct"), {});
        return board.isNotEmpty() ? board + " motherboard" : String();
       #else
        return SystemStats::getDeviceDescription().trim();
       #endif
    }
}

String MachineInfo::pcModel (const String& manufacturer, const String& product, const String& version)
{
    const auto clean = [] (const String& t)
    {
        const auto s = t.trim();
        for (auto* placeholder : { "To Be Filled", "O.E.M.", "System manufacturer", "System Product Name", "System Version",
                                   "Default string", "Not Applicable", "Not Specified", "Undefined", "INVALID" })
            if (s.containsIgnoreCase (placeholder)) return String();
        for (auto* placeholder : { "OEM", "None", "N/A", "Unknown" })
            if (s.equalsIgnoreCase (placeholder)) return String();
        return s;
    };

    const auto maker = clean (manufacturer);
    auto model = clean (product);
    // Lenovo puts its type number ("21AH00BDUK") in the product, and the name in the version
    if (maker.equalsIgnoreCase ("LENOVO") && clean (version).containsChar (' '))
        model = clean (version) + (model.isNotEmpty() ? " (" + model + ")" : String());

    if (model.isEmpty()) return {};   // a maker alone isn't a type of machine
    return maker.isEmpty() || model.startsWithIgnoreCase (maker) ? model : maker + " " + model;
}

MachineInfo MachineInfo::current()
{
    MachineInfo m;
    m.os = osName();
    m.machine = machineType();

    m.processor = SystemStats::getCpuModel().trim();
    if (m.processor.isEmpty()) m.processor = SystemStats::getCpuVendor().trim();
    const int cores = SystemStats::getNumPhysicalCpus();
    if (cores > 0) m.processor << (m.processor.isEmpty() ? "" : ", ") << cores << (cores == 1 ? " core" : " cores");

    const int gb = roundToInt (SystemStats::getMemorySizeInMegabytes() / 1024.0);
    if (gb > 0) m.memory = String (gb) + " GB memory";

    m.process = BuildInfo::architecture();
   #if JUCE_MAC
    if (translatedByRosetta()) m.process << " (translated by Rosetta)";
   #endif
    return m;
}

String MachineInfo::describe() const
{
    StringArray s { os, machine, processor, memory, process.isNotEmpty() ? "TestRig running as " + process : String() };
    s.removeEmptyStrings();
    return s.joinIntoString ("; ");
}
