// The web on Fortuan OS: the few settings that make Firefox fit in. Copied into the profile at every start of the web (fortuan-system/web).
// Firefox itself is Mozilla's own build, unchanged; all of this uses settings it has.
user_pref("toolkit.legacyUserProfileCustomizations.stylesheets", true);   // chrome/userChrome.css: the window's frame and the small video
user_pref("browser.tabs.inTitlebar", 1);                                  // it draws its own top, openbox adds nothing
// The small video: comes by itself when the window is put away or another tab is opened while something plays
user_pref("media.videocontrols.picture-in-picture.enable-when-occluded.enabled", true);
user_pref("media.videocontrols.picture-in-picture.enable-when-switching-tabs.enabled", true);
user_pref("media.videocontrols.picture-in-picture.video-toggle.has-used", true);   // the small icon, without its long introduction
user_pref("media.hardwaremediakeys.enabled", true);                       // Fortuan pauses and resumes the video through this (MPRIS)
user_pref("media.cubeb.backend", "pulse-rust");                           // the web's own outlet (fortuan-web-sound), never the sound card
user_pref("browser.shell.checkDefaultBrowser", false);
user_pref("browser.startup.couldRestoreSession.count", -1);               // no bar that offers the last tabs
user_pref("ui.systemUsesDarkTheme", 1);
user_pref("extensions.activeThemeID", "firefox-compact-dark@mozilla.org");
