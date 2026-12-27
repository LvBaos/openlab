#pragma once
#include "Timeline.h"
#include "AutoPitchPanel.h"
#include "EffectsPanel.h"
#include "Extras.h"
#include "StartScreen.h"
#include "Updater.h"
#include "ClipMenu.h"
using namespace juce;
struct MainComponent : Timeline, Timer, FileDragAndDropTarget {
  Theme theme; AutoPitchPanel tune { *this }; EffectsPanel fx { *this };
  EditPanel editor { *this }; DrumPanel drums { *this }; KeysPanel keys; TextEditor lyrics; StartScreen home; Slider vol; float level = 0; int frame = 0;
  TextButton tabEdit { "Editor" }, tabDrum { "Drums" }, tabKeys { "Keys" }, tabNote { "Lyrics" };
  static PropertiesFile::Options prefOptions() { PropertiesFile::Options o; o.applicationName = "OpenLab"; o.filenameSuffix = "settings"; o.osxLibrarySubFolder = "Application Support"; return o; }
  PropertiesFile prefs { prefOptions() }; bool animate = prefs.getBoolValue ("animate", true);
  void clipMenu() override { showClipMenu (*this); }
  void instrument (float* d, int n) override { keys.render (d, n, rate); }
  TextButton bMenu { "Menu" }, bUndo { "Undo" }, bRedo { "Redo" }, bStart { "|<" }, bPlay { "Play" }, bRec { "Rec" }, bAdd { "+ Track" }, tabTune { "AutoPitch" }, tabFx { "FX Effects" };
  ToggleButton tMon { "Monitor" }, tClick { "Click" }, tSnap { "Snap" }; Slider tempo, gain, pan;
  MainComponent() {
    setLookAndFeel (&theme);
    for (auto* c : std::initializer_list<Component*> { &bMenu, &bUndo, &bRedo, &bStart, &bPlay, &bRec, &bAdd, &tabTune, &tabFx, &tMon, &tClick, &tSnap, &tempo, &gain, &pan, &vol, &tabEdit, &tabDrum, &tabKeys, &tabNote }) addAndMakeVisible (c);
    for (auto* c : std::initializer_list<Component*> { &tune, &fx, &editor, &drums, &keys, &lyrics }) addChildComponent (c);
    lyrics.setMultiLine (true); lyrics.setReturnKeyStartsNewLine (true); lyrics.setTextToShowWhenEmpty ("Loi bai hat / ghi chu...", Colours::grey); lyrics.onTextChange = [this] { notes = lyrics.getText(); };
    vol.setSliderStyle (Slider::LinearBar); vol.setRange (0, 1.5, 0.01); vol.setValue (1); vol.setTextValueSuffix (" master"); vol.onValueChange = [this] { master = (float) vol.getValue(); };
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
    { int i = 0; for (auto* b : { &tabTune, &tabFx, &tabEdit, &tabDrum, &tabKeys, &tabNote }) { b->onClick = [this, i] { showTab (i); }; ++i; } }
    fx.preset = [this] (int id) { applyPreset (id); };
    for (auto* c : getChildren()) c->setWantsKeyboardFocus (false);
    setWantsKeyboardFocus (true); addAndMakeVisible (home); setupHome(); addTrack(); showTab (0); setSize (1000, 640); setAudioChannels (1, 2); startTimerHz (30); if (prefs.getBoolValue ("autoUpdate", true)) checkForUpdate (false);
  }
  void setupHome() {
    home.recent.restoreFromString (prefs.getValue ("recent")); home.refresh();
    home.onNew = [this] { guard ([this] { newProject(); home.setVisible (false); }); };
    home.onBrowse = [this] { pick ("*.openlab", false, [this] (File f) { openProject (f); }); };
    home.onOpen = [this] (File f) { openProject (f); };
    home.onBack = [this] { home.setVisible (false); };
  }
  // ask before throwing away edits
  void guard (std::function<void()> go) {
    if (undos.empty()) { go(); return; }
    AlertWindow::showOkCancelBox (MessageBoxIconType::QuestionIcon, "OpenLab", "Discard changes that are not saved?", "Discard", "Cancel", nullptr,
      ModalCallbackFunction::create ([go] (int ok) { if (ok) go(); }));
  }
  void remember (const File& f) { home.recent.addFile (f); prefs.setValue ("recent", home.recent.toString()); home.refresh(); }
  void openProject (File f) { guard ([this, f] { if (! f.existsAsFile() || rate <= 0) return; playing = false; load (f); remember (f); home.setVisible (false); }); }
  void newProject() {
    const ScopedLock sl (lock); playing = false; recording = false; tracks.clear(); undos.clear(); redos.clear();
    pos = 0; scroll = 0; loopOn = false; bpm = 120; master = 1.0f; notes.clear(); addTrack();
  }
  ~MainComponent() override { shutdownAudio(); setLookAndFeel (nullptr); }
  void showTab (int t) {
    Component* pages[] = { &tune, &fx, &editor, &drums, &keys, &lyrics }; TextButton* tabs[] = { &tabTune, &tabFx, &tabEdit, &tabDrum, &tabKeys, &tabNote };
    for (int i = 0; i < 6; ++i) { tabs[i]->setToggleState (i == t, dontSendNotification);
      if (i != t) pages[i]->setVisible (false); else if (animate) Desktop::getInstance().getAnimator().fadeIn (pages[i], 220); else { pages[i]->setAlpha (1); pages[i]->setVisible (true); } }
    keysOn = t == 4;
  }
  void select (int i) override { sel = i; selClip = -1; gain.setValue (cur().gain, dontSendNotification); pan.setValue (cur().pan, dontSendNotification); tune.refresh(); fx.refresh(); lyrics.setText (notes, false); vol.setValue (master, dontSendNotification); tempo.setValue (bpm, dontSendNotification); repaint(); }
  void menu() {
    PopupMenu m; const char* items[] = { "Import audio", "Open project", "Save project", "Export WAV", "Audio device", "Split (S)", "Duplicate (D)", "Delete clip", "Delete track", "Animations", "Home / Projects", "Check for updates", "Auto check updates" };
    for (int i = 0; i < 13; ++i) m.addItem (i + 1, items[i], true, (i == 9 && animate) || (i == 12 && prefs.getBoolValue ("autoUpdate", true)));
    m.showMenuAsync (PopupMenu::Options().withTargetComponent (bMenu), [this] (int id) {
      if (id == 1) pick ("*.wav;*.mp3;*.m4a;*.mp4;*.aac;*.flac;*.ogg;*.aiff", false, [this] (File f) { import (f); });
      if (id == 2) pick ("*.openlab", false, [this] (File f) { openProject (f); });
      if (id == 3) pick ("*.openlab", true, [this] (File f) { auto file = f.withFileExtension ("openlab"); save (file); undos.clear(); remember (file); });
      if (id == 4) pick ("*.wav", true, [this] (File f) { exportMix (f.withFileExtension ("wav")); });
      if (id == 5) { auto* s = new AudioDeviceSelectorComponent (deviceManager, 1, 2, 2, 2, false, false, false, false);
        s->setSize (500, 400); DialogWindow::LaunchOptions o; o.content.setOwned (s); o.dialogTitle = "Audio"; o.launchAsync(); }
      if (id == 6) split(); if (id == 7) duplicate(); if (id == 8) erase(); if (id == 9) dropTrack(); if (id == 10) { animate = ! animate; prefs.setValue ("animate", animate); bRec.setAlpha (1); }
      if (id == 11) { home.refresh(); home.setVisible (true); home.toFront (false); }
      if (id == 12) checkForUpdate (true);
      if (id == 13) prefs.setValue ("autoUpdate", ! prefs.getBoolValue ("autoUpdate", true)); });
  }
  bool keyPressed (const KeyPress& k) override {
    if (home.isVisible()) return false;
    if (k.getModifiers().isCommandDown()) { if (k.getKeyCode() == 'C') { clipAction (*this, 1); return true; } if (k.getKeyCode() == 'X') { clipAction (*this, 2); return true; } if (k.getKeyCode() == 'V') { clipAction (*this, 3); return true; } if (k.getKeyCode() == 'Z') bUndo.onClick(); else if (k.getKeyCode() == 'Y') bRedo.onClick(); else return false; return true; }
    if (k == KeyPress::spaceKey) bPlay.onClick(); else if (k.getKeyCode() == 'R') bRec.onClick(); else if (k.getKeyCode() == 'S') split();
    else if (k.getKeyCode() == 'D') duplicate(); else if (k == KeyPress::deleteKey || k == KeyPress::backspaceKey) erase(); else return false;
    return true;
  }
  // drag & drop: drop on a track to place there, below the tracks to make a new one
  bool isInterestedInFileDrag (const StringArray& files) override {
    for (auto& f : files) if (File (f).hasFileExtension ("wav;mp3;m4a;mp4;aac;flac;ogg;aif;aiff;openlab")) return true;
    return false;
  }
  void filesDropped (const StringArray& files, int x, int y) override {
    if (recording || rate <= 0) return;
    if (File (files[0]).hasFileExtension ("openlab")) { playing = false; openProject (File (files[0])); return; }
    home.setVisible (false);
    const int64 at = snap (toSample (x)); int row = jmax (0, (y - rulerY - 20) / rowH);
    for (auto& path : files) {
      if (! isInterestedInFileDrag (StringArray (path)) || File (path).hasFileExtension ("openlab")) continue;
      if (row < (int) tracks.size()) select (row); else addTrack();
      pos = at; import (File (path)); row = sel + 1;
    }
  }
  void timerCallback() override { bPlay.setButtonText (playing ? "Stop" : "Play"); bRec.setButtonText (recording ? "Stop rec" : "Rec"); ++frame; float now = peak.exchange (0); level = animate ? jmax (now, level * 0.85f) : now;
    bRec.setAlpha (animate && recording ? 0.7f + 0.3f * std::sin (frame * 0.3f) : 1.0f); repaint (0, 0, getWidth(), getHeight() - 270); }
  void paintOverChildren (Graphics& g) override {
    g.setColour (level > 0.98f ? Colours::red : Colour (0xff19c3a6)); g.fillRoundedRectangle (vol.getX() + 0.0f, vol.getBottom() + 2.0f, vol.getWidth() * jmin (1.0f, level), 4.0f, 2.0f);
    int s = rate > 0 ? int (pos / rate) : 0; g.setColour (Colours::white); g.setFont (20.0f);
    g.drawText (String::formatted ("%02d:%02d", s / 60, s % 60), getWidth() / 2 + 110, 10, 70, 30, Justification::centred);
  }
  void resized() override {
    home.setBounds (getLocalBounds()); auto a = getLocalBounds(); auto top = a.removeFromTop (50).reduced (6, 9);
    for (auto* c : { &bMenu, &bUndo, &bRedo }) c->setBounds (top.removeFromLeft (60).reduced (2));
    tempo.setBounds (top.removeFromLeft (90).reduced (2)); vol.setBounds (top.removeFromLeft (100).reduced (2));
    int x = getWidth() / 2 - 80; for (auto* c : { &bStart, &bPlay, &bRec }) { c->setBounds (x, top.getY(), 60, top.getHeight()); x += 64; }
    for (auto* c : { &tSnap, &tClick, &tMon }) c->setBounds (top.removeFromRight (c == &tMon ? 90 : 70));
    auto tabs = a.removeFromBottom (36).reduced (6, 4); for (auto* b : { &tabTune, &tabFx, &tabEdit, &tabDrum, &tabKeys, &tabNote }) b->setBounds (tabs.removeFromLeft (95).reduced (2, 0)); bAdd.setBounds (tabs.removeFromRight (100));
    auto bottom = a.removeFromBottom (230); auto mix = bottom.removeFromRight (100);
    gain.setBounds (mix.removeFromTop (130).reduced (8)); pan.setBounds (mix.reduced (18)); tune.setBounds (bottom); for (auto* c : std::initializer_list<Component*> { &fx, &editor, &drums, &keys, &lyrics }) c->setBounds (bottom);
  }
  void paint (Graphics& g) override { Timeline::paint (g); g.setColour (Colour (0xff111216)); g.fillRect (0, getHeight() - 266, getWidth(), 266);
    g.setColour (Colours::grey); g.drawText ("Volume / Pan", getWidth() - 100, getHeight() - 56, 100, 18, Justification::centred); }
};
