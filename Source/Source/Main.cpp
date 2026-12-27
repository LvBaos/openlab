#include <JuceHeader.h>
#include "UI/MainComponent.h"

struct Window : juce::DocumentWindow {
  Window() : DocumentWindow (juce::String ("OpenLab ") + ProjectInfo::versionString, juce::Colours::black, allButtons) {
    setUsingNativeTitleBar (true); setContentOwned (new MainComponent(), true); setResizable (true, false);
    centreWithSize (getWidth(), getHeight()); setVisible (true); setFullScreen (true); }
  void closeButtonPressed() override { juce::JUCEApplication::getInstance()->systemRequestedQuit(); }
};
struct OpenLab : juce::JUCEApplication {
  std::unique_ptr<Window> window;
  const juce::String getApplicationName() override { return "OpenLab"; }
  const juce::String getApplicationVersion() override { return ProjectInfo::versionString; }
  void initialise (const juce::String&) override { window = std::make_unique<Window>(); }
  void shutdown() override { window = nullptr; }
};
START_JUCE_APPLICATION (OpenLab)
