#pragma once
#include <JuceHeader.h>
#if JUCE_WINDOWS
bool decodeWithMediaFoundation (const wchar_t*, std::vector<float>&, int&, int&);
#endif
inline bool decodeFile (const juce::File& f, juce::AudioBuffer<float>& b, double& sr) {
  juce::AudioFormatManager fm; fm.registerBasicFormats(); // macOS reads m4a here (CoreAudio)
  std::unique_ptr<juce::AudioFormatReader> r (fm.createReaderFor (f));
  if (r != nullptr) { b.setSize ((int) r->numChannels, (int) r->lengthInSamples); sr = r->sampleRate; return r->read (&b, 0, b.getNumSamples(), 0, true, true); }
 #if JUCE_WINDOWS
  std::vector<float> data; int ch = 0, rate = 0;
  if (! decodeWithMediaFoundation (f.getFullPathName().toWideCharPointer(), data, ch, rate)) return false;
  b.setSize (ch, (int) data.size() / ch); sr = rate;
  for (int c = 0; c < ch; ++c) for (int i = 0; i < b.getNumSamples(); ++i) b.setSample (c, i, data[(size_t) (i * ch + c)]);
  return true;
 #elif JUCE_LINUX
  juce::TemporaryFile wav (".wav"); juce::ChildProcess p; // needs ffmpeg installed
  if (! p.start (juce::StringArray { "ffmpeg", "-y", "-i", f.getFullPathName(), wav.getFile().getFullPathName() }) || ! p.waitForProcessToFinish (60000)) return false;
  return wav.getFile().existsAsFile() && decodeFile (wav.getFile(), b, sr);
 #else
  return false;
 #endif
}
