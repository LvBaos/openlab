#pragma once
#include "Timeline.h"
#include "AutoPitchPanel.h"
#include "EffectsPanel.h"
using namespace juce;
struct MainComponent : Timeline, Timer {
  Theme theme; AutoPitchPanel tune { *this }; EffectsPanel fx { *this };
  TextButton bMenu { "Menu" }, bUndo { "Undo" }, bRedo { "Redo" }, bStart { "|<" }, bPlay { "Play" }, bRec { "Rec" }, bAdd { "+ Track" }, tabTune { "AutoPitch" }, tabFx { "FX Effects" };
  ToggleButton tMon { "Monitor" }, tClick { "Click" }, tSnap { "Snap" }; Slider tempo, gain, pan;
  MainComponent() {
    setLookAndFeel (&theme);
    for (auto* c : std::initializer_list<Component*> { &bMenu, &bUndo, &bRedo, &bStart, &bPlay, &bRec, &bAdd, &tabTune, &tabFx, &tMon, &tClick, &tSnap, &tempo, &gain, &pan, &tune }) addAndMakeVisible (c);
    addChildComponent (fx);
    tempo.setSliderStyle (Slider::LinearBar); tempo.setRange (40, 240, 1); tempo.setValue (bpm); tempo.setTextValueSuffix (" bpm");
    tempo.onValueChange = [this] { const ScopedLock sl (lock); bpm = tempo.getValue(); };
    makeKnob (gain); gain.setRange (0, 1.5, 0.01); makeKnob (pan); pan.setRange (-1, 1, 0.01);
    gain.onValueChange = [this] { cur().gain = (float) gain.getValue(); }; pan.onValueChange = [this] { cur().pan = (float) pan.getValue(); };
    tMon.onClick = [this] { mon = tMon.getToggleState(); }; tClick.onClick = [this] { click = tClick.getToggleState(); }; tSnap.onClick = [this] { snapOn = tSnap.getToggleState(); };
    bUndo.onClick = [this] { step (undos, redos); }; bRedo.onClick = [this] { step (redos, undos); };
    bStart.onClick = [this] { if (! recording) pos = 0; scroll = 0; };
    bPlay.onClick = [this] { if (recording) stopRec(); playing = ! playing; };
    bRec.onClick = [this] { if (recording) { stopRec(); playing = false; return; }
      const ScopedLock sl (lock); recTrack = sel; recStart = pos; recLen = 0; recording = true; playing = true; };
    bAdd.onClick = [this] { addTrack(); }; bMenu.onClick = [this] { menu(); };
    tabTune.onClick = [this] { showTab (true); }; tabFx.onClick = [this] { showTab (false); };
    fx.preset = [this] (int id) { applyPreset (id); };
    for (auto* c : getChildren()) c->setWantsKeyboardFocus (false);
    setWantsKeyboardFocus (true); addTrack(); showTab (true); setSize (1000, 640); setAudioChannels (1, 2); startTimerHz (30);
  }
  ~MainComponent() override { shutdownAudio(); setLookAndFeel (nullptr); }
  void showTab (bool t) { tune.setVisible (t); fx.setVisible (! t); tabTune.setToggleState (t, dontSendNotification); tabFx.setToggleState (! t, dontSendNotification); }
  void select (int i) override { sel = i; selClip = -1; gain.setValue (cur().gain, dontSendNotification); pan.setValue (cur().pan, dontSendNotification); tune.refresh(); fx.refresh(); repaint(); }
  void menu() {
    PopupMenu m; const char* items[] = { "Import audio", "Open project", "Save project", "Export WAV", "Audio device", "Split (S)", "Duplicate (D)", "Delete clip", "Delete track" };
    for (int i = 0; i < 9; ++i) m.addItem (i + 1, items[i]);
    m.showMenuAsync (PopupMenu::Options().withTargetComponent (bMenu), [this] (int id) {
      if (id == 1) pick ("*.wav;*.mp3;*.m4a;*.mp4;*.aac;*.flac;*.ogg;*.aiff", false, [this] (File f) { import (f); });
      if (id == 2) pick ("*.openlab", false, [this] (File f) { load (f); });
      if (id == 3) pick ("*.openlab", true, [this] (File f) { save (f.withFileExtension ("openlab")); });
      if (id == 4) pick ("*.wav", true, [this] (File f) { exportMix (f.withFileExtension ("wav")); });
      if (id == 5) { auto* s = new AudioDeviceSelectorComponent (deviceManager, 1, 2, 2, 2, false, false, false, false);
        s->setSize (500, 400); DialogWindow::LaunchOptions o; o.content.setOwned (s); o.dialogTitle = "Audio"; o.launchAsync(); }
      if (id == 6) split(); if (id == 7) duplicate(); if (id == 8) erase(); if (id == 9) dropTrack(); });
  }
  bool keyPressed (const KeyPress& k) override {
    if (k.getModifiers().isCommandDown()) { if (k.getKeyCode() == 'Z') bUndo.onClick(); else if (k.getKeyCode() == 'Y') bRedo.onClick(); else return false; return true; }
    if (k == KeyPress::spaceKey) bPlay.onClick(); else if (k.getKeyCode() == 'R') bRec.onClick(); else if (k.getKeyCode() == 'S') split();
    else if (k.getKeyCode() == 'D') duplicate(); else if (k == KeyPress::deleteKey || k == KeyPress::backspaceKey) erase(); else return false;
    return true;
  }
  void timerCallback() override { bPlay.setButtonText (playing ? "Stop" : "Play"); bRec.setButtonText (recording ? "Stop rec" : "Rec"); repaint (0, 0, getWidth(), getHeight() - 270); }
  void paintOverChildren (Graphics& g) override {
    int s = rate > 0 ? int (pos / rate) : 0; g.setColour (Colours::white); g.setFont (20.0f);
    g.drawText (String::formatted ("%02d:%02d", s / 60, s % 60), getWidth() / 2 + 110, 10, 70, 30, Justification::centred);
  }
  void resized() override {
    auto a = getLocalBounds(); auto top = a.removeFromTop (50).reduced (6, 9);
    for (auto* c : { &bMenu, &bUndo, &bRedo }) c->setBounds (top.removeFromLeft (60).reduced (2));
    tempo.setBounds (top.removeFromLeft (90).reduced (2));
    int x = getWidth() / 2 - 80; for (auto* c : { &bStart, &bPlay, &bRec }) { c->setBounds (x, top.getY(), 60, top.getHeight()); x += 64; }
    for (auto* c : { &tSnap, &tClick, &tMon }) c->setBounds (top.removeFromRight (c == &tMon ? 90 : 70));
    auto tabs = a.removeFromBottom (36).reduced (6, 4); tabTune.setBounds (tabs.removeFromLeft (110)); tabFx.setBounds (tabs.removeFromLeft (110).reduced (4, 0)); bAdd.setBounds (tabs.removeFromRight (100));
    auto bottom = a.removeFromBottom (230); auto mix = bottom.removeFromRight (100);
    gain.setBounds (mix.removeFromTop (130).reduced (8)); pan.setBounds (mix.reduced (18)); tune.setBounds (bottom); fx.setBounds (bottom);
  }
  void paint (Graphics& g) override { Timeline::paint (g); g.setColour (Colour (0xff111216)); g.fillRect (0, getHeight() - 266, getWidth(), 266);
    g.setColour (Colours::grey); g.drawText ("Volume / Pan", getWidth() - 100, getHeight() - 56, 100, 18, Justification::centred); }
};
