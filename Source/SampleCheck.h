#pragma once

#include <cstdint>
#include <cstring>
#include <cmath>

//==============================================================================
/** Classifies samples by their bits, so the answer can't be changed by
    -ffast-math or by the FTZ/DAZ state of the thread doing the checking
    (with DAZ on, a denormal compares equal to 0 and std::fpclassify may
    still be fine, but x != 0 isn't).
*/
namespace SampleCheck
{
    enum class Kind { zero, normal, subnormal, inf, nan };

    inline Kind classify (float x) noexcept
    {
        std::uint32_t bits;
        std::memcpy (&bits, &x, sizeof bits);
        const auto exponent = (bits >> 23) & 0xffu;
        const auto mantissa = bits & 0x7fffffu;

        if (exponent == 0xffu)  return mantissa != 0 ? Kind::nan : Kind::inf;
        if (exponent == 0)      return mantissa != 0 ? Kind::subnormal : Kind::zero;
        return Kind::normal;
    }

    /** |x| as a double, exact for denormals whatever the FTZ state. */
    inline double magnitude (float x) noexcept
    {
        std::uint32_t bits;
        std::memcpy (&bits, &x, sizeof bits);
        bits &= 0x7fffffffu;
        const auto exponent = (int) (bits >> 23);
        const auto mantissa = (double) (bits & 0x7fffffu);

        if (exponent == 0)
            return std::ldexp (mantissa, -149);               // 0 or a denormal

        return std::ldexp (mantissa + 8388608.0, exponent - 150);
    }

    /** Running tally over a block or a whole render. */
    struct Tally
    {
        std::int64_t samples = 0, nans = 0, infs = 0, subnormals = 0;
        double peak = 0;                       // over the finite samples
        std::int64_t firstBadSample = -1;      // index within what was scanned
        int firstBadChannel = -1;

        void scan (const float* const* channels, int numChannels, int numSamples, std::int64_t offset = 0) noexcept
        {
            for (int ch = 0; ch < numChannels; ++ch)
            {
                const float* d = channels[ch];

                for (int i = 0; i < numSamples; ++i)
                {
                    switch (classify (d[i]))
                    {
                        case Kind::nan:
                        case Kind::inf:
                            if (classify (d[i]) == Kind::nan) ++nans; else ++infs;
                            if (firstBadSample < 0 || offset + i < firstBadSample)
                            {
                                firstBadSample = offset + i;
                                firstBadChannel = ch;
                            }
                            break;

                        case Kind::subnormal:
                            ++subnormals;
                            peak = peak > magnitude (d[i]) ? peak : magnitude (d[i]);
                            break;

                        case Kind::normal:
                        {
                            const double m = std::fabs ((double) d[i]);
                            peak = peak > m ? peak : m;
                            break;
                        }

                        case Kind::zero:
                            break;
                    }
                }
            }

            samples += (std::int64_t) numSamples * numChannels;
        }

        bool bad() const noexcept { return nans + infs > 0; }
    };
}
