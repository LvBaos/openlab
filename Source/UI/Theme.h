#pragma once
#include <JuceHeader.h>
struct Theme : juce::LookAndFeel_V4 {
  Theme() { using namespace juce;
    setColour (TextButton::buttonColourId, Colour (0xff1c1e25)); setColour (TextButton::buttonOnColourId, Colour (0xff4a4f5e));
    setColour (ComboBox::backgroundColourId, Colour (0xff1c1e25)); setColour (ComboBox::outlineColourId, Colours::transparentBlack);
    setColour (PopupMenu::backgroundColourId, Colour (0xff17181d));
    setColour (Slider::rotarySliderFillColourId, Colour (0xff19c3a6)); setColour (Slider::thumbColourId, Colours::white); }
};
inline void makeKnob (juce::Slider& s) { s.setSliderStyle (juce::Slider::RotaryHorizontalVerticalDrag); s.setTextBoxStyle (juce::Slider::NoTextBox, true, 0, 0); s.setRange (0, 1, 0.01); }
