#pragma once

#include "Theme.h"
#include "SelectableText.h"
#include <memory>

//==============================================================================
/** The result tabs. Each one is given the finished report (or nullptr for
    "nothing yet") and draws from it; none of them change it. */
class ReportView : public juce::Component
{
public:
    virtual void setReport (std::shared_ptr<const TestReport>) = 0;

    /** The tab's results as plain text: what Edit > Copy (Cmd/Ctrl+C) puts on
        the clipboard. Empty when there is nothing to copy. */
    virtual juce::String copyText() const = 0;

    /** The drawn line or card under p (this view's coordinates), for the
        right-click menu's first item: its menu label and its text. */
    struct TextSpot { juce::String label, text; };
    virtual TextSpot textAt (juce::Point<int> p) const;

    /** The tab's drawn text that a drag selects (Edit > Select All selects it all). */
    virtual SelectableText& selectableText() { return textSel; }
    virtual void selectAllText() { selectableText().selectAll(); }

protected:
    /** The text this view draws itself: paint() opens a SelectableText::Scope on it. */
    SelectableText textSel { *this };

    void paintEmpty (juce::Graphics&, const juce::String& what) const;

    /** What each drawn line says, and where: paint() clears it and notes each
        line it draws, so a right-click can copy that line. */
    struct TextArea { juce::Rectangle<float> r; juce::String label, text; };
    std::vector<TextArea> textAreas;
    void noteText (juce::Rectangle<float> r, const juce::String& text, const juce::String& label = "Copy line")
    {
        textAreas.push_back ({ r, label, text });
    }
};

//==============================================================================
class SummaryView final : public ReportView
{
public:
    SummaryView();
    ~SummaryView() override;
    void setReport (std::shared_ptr<const TestReport>) override;
    juce::String copyText() const override;
    TextSpot textAt (juce::Point<int>) const override;
    SelectableText& selectableText() override;
    void paint (juce::Graphics&) override;
    void resized() override;

    std::function<void (int tab)> onOpenTab;   // 1 aliasing, 2 denormals, 3 NaN/Inf, 4 response, 5 distortion, 6 parameter noise, 7 settings

private:
    class Content;
    std::shared_ptr<const TestReport> report;
    juce::Viewport viewport;
    std::unique_ptr<Content> content;
};

//==============================================================================
class AliasView final : public ReportView,
                        private juce::ComboBox::Listener
{
public:
    AliasView();
    void setReport (std::shared_ptr<const TestReport>) override;
    juce::String copyText() const override;
    void paint (juce::Graphics&) override;
    void resized() override;
    void mouseMove (const juce::MouseEvent&) override;
    void mouseExit (const juce::MouseEvent&) override;
    void mouseDown (const juce::MouseEvent&) override;
    void mouseDrag (const juce::MouseEvent& e) override { mouseDown (e); }
    bool keyPressed (const juce::KeyPress&) override;   // left/right: previous/next note

private:
    std::shared_ptr<const TestReport> report;
    juce::ComboBox rateBox, noteBox;
    juce::TextButton prevButton { "<" }, nextButton { ">" }, worstButton { "Worst" };
    juce::ToggleButton logFreq { "Log frequency" }, markHarmonics { "Mark harmonics" };
    juce::Label rateLabel, noteBoxLabel;

    int rateIndex = 0, selectedNote = -1;   // index into the rate's notes
    juce::Point<float> mouse { -1, -1 };
    juce::Rectangle<float> specArea, chartArea, spectrumArea;   // inner plot rectangles
    juce::Image spectrogram;

    void comboBoxChanged (juce::ComboBox*) override;
    void rebuildImage();
    const AliasRate* rate() const;
    double maxFreq() const;
    Theme::PlotArea spectrogramPlot() const;
    Theme::PlotArea chartPlot() const;
    Theme::PlotArea spectrumPlot() const;
    int noteIndexAtX (float x) const;
    int worstNoteIndex() const;             // at the current rate; -1 if all silent
    void fillNoteBox();
    void selectNote (int index);            // keeps the box, the markers and the spectrum in step

    void paintSpectrogram (juce::Graphics&);
    void paintChart (juce::Graphics&);
    void paintSpectrum (juce::Graphics&);
};

//==============================================================================
class DenormalView final : public ReportView
{
public:
    void setReport (std::shared_ptr<const TestReport>) override;
    juce::String copyText() const override;
    void paint (juce::Graphics&) override;
    void resized() override;
    void mouseMove (const juce::MouseEvent&) override;
    void mouseExit (const juce::MouseEvent&) override;

private:
    std::shared_ptr<const TestReport> report;
    juce::Rectangle<float> findingsArea, timeArea, levelArea;
    juce::Point<float> mouse { -1, -1 };

    Theme::PlotArea timePlot() const;
    Theme::PlotArea levelPlot() const;
};

//==============================================================================
class NaNView final : public ReportView
{
public:
    NaNView();
    ~NaNView() override;
    void setReport (std::shared_ptr<const TestReport>) override;
    juce::String copyText() const override;
    TextSpot textAt (juce::Point<int>) const override;
    SelectableText& selectableText() override;   // the cases (the header line has its own)
    void paint (juce::Graphics&) override;
    void resized() override;

private:
    class Content;
    std::shared_ptr<const TestReport> report;
    juce::Viewport viewport;
    std::unique_ptr<Content> content;
};

//==============================================================================
/** Effects: gain and phase against frequency, one line per sample rate. */
class ResponseView final : public ReportView
{
public:
    ResponseView();
    void setReport (std::shared_ptr<const TestReport>) override;
    juce::String copyText() const override;
    void paint (juce::Graphics&) override;
    void resized() override;
    void mouseMove (const juce::MouseEvent&) override;
    void mouseExit (const juce::MouseEvent&) override;

private:
    std::shared_ptr<const TestReport> report;
    juce::Label channelLabel, smoothLabel;
    juce::ComboBox channelBox, smoothBox;
    juce::ToggleButton unwrap { "Unwrap phase" };

    juce::Rectangle<float> findingsArea, barArea, magArea, phaseArea;
    juce::Point<float> mouse { -1, -1 };

    struct Curve { const ResponseRate* rate; juce::Colour colour; std::vector<float> db, deg; };
    std::vector<Curve> curves;

    bool hasData() const;
    void rebuild();
    double topHz() const;
    Theme::PlotArea magPlot() const;
    Theme::PlotArea phasePlot() const;
};

//==============================================================================
/** Harmonic distortion of one tone, drawn like The Lab's Distortion view:
    the spectrum in dB re the fundamental, log 20 Hz..20 kHz, H2..H10 marked. */
class DistortionView final : public ReportView
{
public:
    DistortionView();
    void setReport (std::shared_ptr<const TestReport>) override;
    juce::String copyText() const override;
    void paint (juce::Graphics&) override;
    void resized() override;
    void mouseMove (const juce::MouseEvent&) override;
    void mouseExit (const juce::MouseEvent&) override;

private:
    std::shared_ptr<const TestReport> report;
    juce::Label rateLabel;
    juce::ComboBox rateBox;
    juce::Rectangle<float> findingsArea, barArea, plotArea;
    juce::Point<float> mouse { -1, -1 };

    const DistortionRate* rate() const;
    Theme::PlotArea plot() const;
    juce::StringArray shownFindings() const;   // the selected rate's, and the notes for all
};

//==============================================================================
/** Parameter noise (opt-in): the parameters worst first; for the one picked,
    its click score through the render and the output round its worst moment,
    with Listen and Save Clip. */
class ParamNoiseView final : public ReportView,
                             private juce::ListBoxModel
{
public:
    ParamNoiseView();
    void setReport (std::shared_ptr<const TestReport>) override;
    juce::String copyText() const override;
    void paint (juce::Graphics&) override;
    void resized() override;
    void mouseMove (const juce::MouseEvent&) override;
    void mouseExit (const juce::MouseEvent&) override;

private:
    std::shared_ptr<const TestReport> report;
    juce::ListBox list { {}, this };
    juce::TextButton listenButton { "Listen" }, saveButton { "Save clip..." };
    juce::Rectangle<float> headerArea, listHeading, traceArea, clipHeading, clipArea;
    juce::Point<float> mouse { -1, -1 };
    std::unique_ptr<juce::FileChooser> chooser;

    const ParamNoiseCase* selected() const;
    Theme::PlotArea tracePlot (const ParamNoiseCase&) const;
    Theme::PlotArea clipPlot (const ParamNoiseCase&) const;
    void listen();
    void saveClip();

    int getNumRows() override;
    void paintListBoxItem (int row, juce::Graphics&, int width, int height, bool selected) override;
    void selectedRowsChanged (int) override { repaint(); }
};

//==============================================================================
/** The plug-in's settings as the tests ran them: every automatable parameter,
    the changed ones marked (bold and an accent bar), filterable. */
class SettingsView final : public ReportView,
                           private juce::ListBoxModel
{
public:
    SettingsView();
    void setReport (std::shared_ptr<const TestReport>) override;
    juce::String copyText() const override;
    TextSpot textAt (juce::Point<int>) const override;
    void selectAllText() override;   // every row shown
    void paint (juce::Graphics&) override;
    void resized() override;

    // a drag down the list selects the rows it passes over
    void mouseDown (const juce::MouseEvent&) override;
    void mouseDrag (const juce::MouseEvent&) override;
    void mouseUp (const juce::MouseEvent&) override;

private:
    std::shared_ptr<const TestReport> report;
    std::vector<const ParamSetting*> shown;
    juce::ToggleButton changedOnly { "Changed only" };
    juce::TextEditor search;
    juce::ListBox list { {}, this };
    int dragFromRow = -1, dragToRow = -1;
    int rowAt (const juce::MouseEvent&);

    void refilter();
    int getNumRows() override { return (int) shown.size(); }
    void paintListBoxItem (int row, juce::Graphics&, int width, int height, bool selected) override;
};
