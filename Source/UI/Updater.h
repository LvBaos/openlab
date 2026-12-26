#pragma once
#include <JuceHeader.h>
using namespace juce;
// reads the latest GitHub release; Windows and AppImage can replace themselves, others open the page
inline std::unique_ptr<InputStream> webOpen (const String& url) {
  return URL (url).createInputStream (URL::InputStreamOptions (URL::ParameterHandling::inAddress).withExtraHeaders ("User-Agent: OpenLab").withConnectionTimeoutMs (15000));
}
inline bool isNewer (const String& remote, const String& local) {
  auto a = StringArray::fromTokens (remote.trimCharactersAtStart ("v"), ".", ""), b = StringArray::fromTokens (local, ".", "");
  for (int i = 0; i < 3; ++i) if (a[i].getIntValue() != b[i].getIntValue()) return a[i].getIntValue() > b[i].getIntValue();
  return false;
}
inline void say (const String& text) { MessageManager::callAsync ([text] { AlertWindow::showMessageBoxAsync (MessageBoxIconType::InfoIcon, "OpenLab", text); }); }
inline void installUpdate (const String& url, int64 size) {
  Thread::launch ([url, size] {
   #if JUCE_WINDOWS
    const File target = File::getSpecialLocation (File::currentExecutableFile);
   #else
    const File target (SystemStats::getEnvironmentVariable ("APPIMAGE", {}));
   #endif
    const File fresh = target.getSiblingFile (target.getFileName() + ".new"), old = target.getSiblingFile (target.getFileName() + ".old");
    fresh.deleteFile();
    { auto in = webOpen (url); FileOutputStream out (fresh); if (in == nullptr || ! out.openedOk()) { say ("Update failed (no network or folder is read-only)."); return; } out.writeFromInputStream (*in, -1); }
    if (fresh.getSize() != size) { fresh.deleteFile(); say ("Update failed: download incomplete."); return; }
    old.deleteFile(); if (! target.moveFileTo (old)) { say ("Update failed: cannot replace the app."); return; }
    if (! fresh.moveFileTo (target)) { old.moveFileTo (target); say ("Update failed: cannot replace the app."); return; }
    target.setExecutePermission (true); say ("Updated. Save your work, then restart OpenLab.");
  });
}
inline void checkForUpdate (bool tellIfNone) {
  const String current = ProjectInfo::versionString;
  Thread::launch ([tellIfNone, current] {
    auto in = webOpen ("https://api.github.com/repos/LvBaos/openlab/releases/latest");
    const var json = in != nullptr ? JSON::parse (in->readEntireStreamAsString()) : var();
    const String tag = json["tag_name"].toString(), page = json["html_url"].toString();
    if (tag.isEmpty() || ! isNewer (tag, current)) { if (tellIfNone) say (tag.isEmpty() ? "Could not check for updates." : "You have the latest version."); return; }
    String url; int64 size = 0;
   #if JUCE_WINDOWS
    const String wanted = ".exe";
   #elif JUCE_LINUX
    const String wanted = SystemStats::getEnvironmentVariable ("APPIMAGE", {}).isNotEmpty() ? ".AppImage" : "";
   #else
    const String wanted;
   #endif
    if (auto* assets = json["assets"].getArray()) for (auto& a : *assets)
      if (wanted.isNotEmpty() && a["name"].toString().endsWith (wanted)) { url = a["browser_download_url"].toString(); size = (int64) a["size"]; }
    MessageManager::callAsync ([tag, page, url, size] {
      AlertWindow::showOkCancelBox (MessageBoxIconType::QuestionIcon, "OpenLab " + tag + " is available", url.isEmpty() ? "Open the download page?" : "Download and install now?",
        url.isEmpty() ? "Open page" : "Update", "Later", nullptr, ModalCallbackFunction::create ([page, url, size] (int ok) {
          if (! ok) return; if (url.isEmpty()) URL (page).launchInDefaultBrowser(); else installUpdate (url, size); }));
    });
  });
}
