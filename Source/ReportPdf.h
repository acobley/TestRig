#pragma once

#include "TestTypes.h"

//==============================================================================
/** The finished report as a PDF (A4 landscape): a title page with the
    verdict and the text summary, then one page per results tab, each a
    picture of the tab as the app shows it.
*/
namespace ReportPdf
{
    struct Page
    {
        juce::String title;      // "Aliasing"
        Verdict verdict = Verdict::notRun;
        juce::String summary;    // one line under the heading
        juce::Image picture;     // the tab
    };

    bool write (const TestReport&, const std::vector<Page>&, const juce::File&);
}
