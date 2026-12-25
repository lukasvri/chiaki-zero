.pragma library

// Search index for the Settings window: entries of { page, rowId, title, keywords }.
// page = SettingsDialog page id, rowId = SettingRow.rowId on that page ("" = just open the page).
// Titles are translated at display time (context "SettingsSearchIndex"); keywords are extra
// lower-case search words (English, plus a few Norwegian ones). Keep in sync with the pages by hand:
// SettingsDialog logs a warning when a rowId is not found on its page.

var entries = [
    // ---- Stream ----
    { page: "stream", rowId: "settingsFor", title: QT_TRANSLATE_NOOP("SettingsSearchIndex", "Settings for Home or Away"), keywords: "home away hjemme borte lan psn internett internet location sted local remote" },
    { page: "stream", rowId: "thisPc", title: QT_TRANSLATE_NOOP("SettingsSearchIndex", "This PC"), keywords: "denne pc maskin anbefalt for denne pc gpu skjerm wifi kabel this pc computer recommended for this pc gpu display wi-fi wired hardware system" },
    { page: "stream", rowId: "locationMode", title: QT_TRANSLATE_NOOP("SettingsSearchIndex", "Choose Home or Away"), keywords: "automatisk alltid hjemme borte detect automatic always home away force" },
    { page: "stream", rowId: "streamProfile", title: QT_TRANSLATE_NOOP("SettingsSearchIndex", "Stream profile"), keywords: "profil profile anbefalt recommended 30 fps svak tilkobling weak connection preset kvalitet quality" },
    { page: "stream", rowId: "fps", title: QT_TRANSLATE_NOOP("SettingsSearchIndex", "Frame rate"), keywords: "fps 30 60 framerate bildefrekvens" },
    { page: "stream", rowId: "bitrate", title: QT_TRANSLATE_NOOP("SettingsSearchIndex", "Maximum bitrate"), keywords: "mbps bandwidth bitrate båndbredde bithastighet speed" },
    { page: "stream", rowId: "codec", title: QT_TRANSLATE_NOOP("SettingsSearchIndex", "Video codec"), keywords: "h264 h265 hevc hdr codec kodek format" },
    { page: "stream", rowId: "resolution", title: QT_TRANSLATE_NOOP("SettingsSearchIndex", "Resolution"), keywords: "720p 1080p oppløsning ps5" },
    { page: "stream", rowId: "autoBitrate", title: QT_TRANSLATE_NOOP("SettingsSearchIndex", "Adaptive bitrate"), keywords: "auto bitrate packet loss adaptive adaptiv pakketap automatisk forget glem quality" },
    { page: "stream", rowId: "disconnectAction", title: QT_TRANSLATE_NOOP("SettingsSearchIndex", "When you disconnect"), keywords: "disconnect rest mode sleep standby quit hvilemodus" },
    { page: "stream", rowId: "wifiDroppedNotif", title: QT_TRANSLATE_NOOP("SettingsSearchIndex", "Weak Wi-Fi warning"), keywords: "wifi wlan dropped packets warning trådløst advarsel" },
    { page: "stream", rowId: "suspendAction", title: QT_TRANSLATE_NOOP("SettingsSearchIndex", "When the computer goes to sleep"), keywords: "suspend sleep rest mode hibernate dvale" },
    { page: "stream", rowId: "resolutionPs4", title: QT_TRANSLATE_NOOP("SettingsSearchIndex", "PS4 resolution"), keywords: "ps4 pro 540p 720p 1080p oppløsning" },

    // ---- Picture ----
    { page: "picture", rowId: "pictureFilters", title: QT_TRANSLATE_NOOP("SettingsSearchIndex", "Picture filters"), keywords: "filter filtre upscaling upscaler oppskalering skalering picture bilde fast balanced best zerowave rcas deband banding stripes striper stripar himmel sky" },
    { page: "picture", rowId: "upscaleSharpness", title: QT_TRANSLATE_NOOP("SettingsSearchIndex", "Sharpness"), keywords: "sharpness sharpen sharp soft blurry oversharp zerowave rcas upscaling skarpheit skarphet skarp uskarp chiaki_exp_upscale_sharpness" },
    { page: "picture", rowId: "windowType", title: QT_TRANSLATE_NOOP("SettingsSearchIndex", "Window mode"), keywords: "fullscreen window zoom stretch resize size fullskjerm vindu størrelse" },
    { page: "picture", rowId: "vSync", title: QT_TRANSLATE_NOOP("SettingsSearchIndex", "VSync"), keywords: "vsync vertical sync tearing" },
    { page: "picture", rowId: "matchRefresh", title: QT_TRANSLATE_NOOP("SettingsSearchIndex", "Match display refresh rate"), keywords: "refresh rate hz 144 120 60 monitor oppdateringsfrekvens" },
    { page: "picture", rowId: "statsLevel", title: QT_TRANSLATE_NOOP("SettingsSearchIndex", "Stream statistics"), keywords: "stats statistics overlay latency f2 statistikk" },
    { page: "picture", rowId: "hdrBrightness", title: QT_TRANSLATE_NOOP("SettingsSearchIndex", "HDR brightness"), keywords: "hdr brightness lysstyrke nits peak display target skjerm" },

    // ---- Sound ----
    { page: "sound", rowId: "audioOutDevice", title: QT_TRANSLATE_NOOP("SettingsSearchIndex", "Output device"), keywords: "speaker headphones audio output lyd høyttaler" },
    { page: "sound", rowId: "audioVolume", title: QT_TRANSLATE_NOOP("SettingsSearchIndex", "Volume"), keywords: "volume loudness volum lyd" },
    { page: "sound", rowId: "audioLowLatency", title: QT_TRANSLATE_NOOP("SettingsSearchIndex", "Low-latency audio"), keywords: "audio latency delay sync lyd forsinkelse sound" },
    { page: "sound", rowId: "audioInDevice", title: QT_TRANSLATE_NOOP("SettingsSearchIndex", "Microphone input device"), keywords: "mic microphone input voice chat mikrofon" },
    { page: "sound", rowId: "startMicUnmuted", title: QT_TRANSLATE_NOOP("SettingsSearchIndex", "Microphone on at start"), keywords: "mic unmuted mute microphone" },
    { page: "sound", rowId: "speechProcessing", title: QT_TRANSLATE_NOOP("SettingsSearchIndex", "Speech processing"), keywords: "speex noise suppression echo cancellation støy ekko" },

    // ---- Controller ----
    { page: "controller", rowId: "vibrationStrength", title: QT_TRANSLATE_NOOP("SettingsSearchIndex", "Vibration strength"), keywords: "vibration rumble haptics intensity gain dualsense bluetooth vibrasjon vibrering styrke" },
    { page: "controller", rowId: "btHaptics", title: QT_TRANSLATE_NOOP("SettingsSearchIndex", "DualSense haptics over Bluetooth"), keywords: "bluetooth bt haptics dualsense wireless trådløs" },
    { page: "controller", rowId: "touchpadClicksOnly", title: QT_TRANSLATE_NOOP("SettingsSearchIndex", "Touchpad: clicks only"), keywords: "touchpad touch tap swipe click press berøring flate styreflate dualsense" },
    { page: "controller", rowId: "edgePaddleLb", title: QT_TRANSLATE_NOOP("SettingsSearchIndex", "DualSense Edge: Left back paddle (LB)"), keywords: "dualsense edge paddle lb back button remap bakknapp" },
    { page: "controller", rowId: "edgePaddleRb", title: QT_TRANSLATE_NOOP("SettingsSearchIndex", "DualSense Edge: Right back paddle (RB)"), keywords: "dualsense edge paddle rb back button remap bakknapp" },
    { page: "controller", rowId: "edgePaddleFnL", title: QT_TRANSLATE_NOOP("SettingsSearchIndex", "DualSense Edge: Left Fn button (Fn-L)"), keywords: "dualsense edge fn function button shortcut f1 f2 mic" },
    { page: "controller", rowId: "edgePaddleFnR", title: QT_TRANSLATE_NOOP("SettingsSearchIndex", "DualSense Edge: Right Fn button (Fn-R)"), keywords: "dualsense edge fn function button shortcut f1 f2 mic" },
    { page: "controller", rowId: "edgeL2TriggerMax", title: QT_TRANSLATE_NOOP("SettingsSearchIndex", "DualSense Edge: L2 physical trigger stop"), keywords: "dualsense edge l2 trigger stop hair short medium full" },
    { page: "controller", rowId: "edgeR2TriggerMax", title: QT_TRANSLATE_NOOP("SettingsSearchIndex", "DualSense Edge: R2 physical trigger stop"), keywords: "dualsense edge r2 trigger stop hair short medium full" },
    { page: "controller", rowId: "edgeTriggerDeadzone", title: QT_TRANSLATE_NOOP("SettingsSearchIndex", "DualSense Edge: Trigger deadzone"), keywords: "dualsense edge l2 r2 trigger deadzone threshold" },
    { page: "controller", rowId: "edgeLeftStickCurve", title: QT_TRANSLATE_NOOP("SettingsSearchIndex", "DualSense Edge: Left stick curve"), keywords: "dualsense edge left stick sensitivity curve quick precise steady digital dynamic" },
    { page: "controller", rowId: "edgeLeftStickDeadzone", title: QT_TRANSLATE_NOOP("SettingsSearchIndex", "DualSense Edge: Left stick deadzone"), keywords: "dualsense edge left stick deadzone drift" },
    { page: "controller", rowId: "edgeRightStickCurve", title: QT_TRANSLATE_NOOP("SettingsSearchIndex", "DualSense Edge: Right stick curve"), keywords: "dualsense edge right stick aim sensitivity curve quick precise steady digital dynamic" },
    { page: "controller", rowId: "edgeRightStickDeadzone", title: QT_TRANSLATE_NOOP("SettingsSearchIndex", "DualSense Edge: Right stick deadzone"), keywords: "dualsense edge right stick aim deadzone drift" },
    { page: "controller", rowId: "streamMenuShortcut", title: QT_TRANSLATE_NOOP("SettingsSearchIndex", "Stream menu combo"), keywords: "stream menu l1 r1 l3 r3 shortcut button combo f1 ctrl+o" },
    { page: "controller", rowId: "dpadTouchShortcut", title: QT_TRANSLATE_NOOP("SettingsSearchIndex", "D-pad as touchpad: button combo"), keywords: "dpad touchpad touch swipe emulation shortcut combo" },
    { page: "controller", rowId: "buttonsByPosition", title: QT_TRANSLATE_NOOP("SettingsSearchIndex", "Buttons by position"), keywords: "nintendo xbox layout position label" },
    { page: "controller", rowId: "controllerMapping", title: QT_TRANSLATE_NOOP("SettingsSearchIndex", "Gamepad mapping (SDL)"), keywords: "mapping remap buttons sdl gamepad controller kontroll" },
    { page: "controller", rowId: "steamDeckHaptics", title: QT_TRANSLATE_NOOP("SettingsSearchIndex", "Steam Deck haptics"), keywords: "steam deck haptics rumble vibration linux" },
    { page: "controller", rowId: "verticalDeck", title: QT_TRANSLATE_NOOP("SettingsSearchIndex", "Steam Deck vertical"), keywords: "steam deck vertical motion gyro portrait" },

    // ---- Keyboard & mouse ----
    { page: "keyboardMouse", rowId: "", title: QT_TRANSLATE_NOOP("SettingsSearchIndex", "Keyboard and mouse"), keywords: "keyboard mouse wasd aim sensitivity bindings keys keymap tastatur mus" },
    { page: "keyboardMouse", rowId: "keyboardEnabled", title: QT_TRANSLATE_NOOP("SettingsSearchIndex", "Play with keyboard and mouse"), keywords: "keyboard mouse play enable kbm tastatur mus spill" },
    { page: "keyboardMouse", rowId: "kbmPreset", title: QT_TRANSLATE_NOOP("SettingsSearchIndex", "Key layout"), keywords: "preset gaming classic menu wasd layout oppsett" },
    { page: "keyboardMouse", rowId: "kbmBindings", title: QT_TRANSLATE_NOOP("SettingsSearchIndex", "Key bindings"), keywords: "keys bindings keymap rebind taster" },
    { page: "keyboardMouse", rowId: "mouseAimEnabled", title: QT_TRANSLATE_NOOP("SettingsSearchIndex", "Mouse moves the camera"), keywords: "mouse aim camera look right stick sikte" },
    { page: "keyboardMouse", rowId: "mouseSensitivity", title: QT_TRANSLATE_NOOP("SettingsSearchIndex", "Mouse sensitivity"), keywords: "mouse sensitivity speed dpi aim følsomhet" },
    { page: "keyboardMouse", rowId: "mouseBoost", title: QT_TRANSLATE_NOOP("SettingsSearchIndex", "Flick boost"), keywords: "mouse flick boost fast turn acceleration speed" },
    { page: "keyboardMouse", rowId: "mouseAntiDeadzone", title: QT_TRANSLATE_NOOP("SettingsSearchIndex", "Anti-deadzone"), keywords: "mouse anti deadzone dead zone stick" },
    { page: "keyboardMouse", rowId: "mouseInvertY", title: QT_TRANSLATE_NOOP("SettingsSearchIndex", "Invert vertical"), keywords: "mouse invert y vertical inverted" },
    { page: "keyboardMouse", rowId: "kbmVehicleToggle", title: QT_TRANSLATE_NOOP("SettingsSearchIndex", "Toggle vehicle controls"), keywords: "vehicle car drive driving caps lock toggle layer bil kjøre kjøretøy" },
    { page: "keyboardMouse", rowId: "kbmBindingLayer", title: QT_TRANSLATE_NOOP("SettingsSearchIndex", "Vehicle key bindings"), keywords: "vehicle car driving keys bindings layer on foot accelerate brake handbrake bil taster" },
    { page: "keyboardMouse", rowId: "mouseTouchEnabled", title: QT_TRANSLATE_NOOP("SettingsSearchIndex", "Mouse as touchpad"), keywords: "mouse touchpad touch click" },
    { page: "keyboardMouse", rowId: "ps5KeyboardTyping", title: QT_TRANSLATE_NOOP("SettingsSearchIndex", "Type into PS5 text fields"), keywords: "ps5 keyboard typing text input search tastatur skrive" },

    // ---- Consoles / Account ----
    { page: "consoles", rowId: "", title: QT_TRANSLATE_NOOP("SettingsSearchIndex", "Consoles"), keywords: "ps5 ps4 console register add wake hidden unhide delete auto connect konsoll" },
    { page: "account", rowId: "", title: QT_TRANSLATE_NOOP("SettingsSearchIndex", "PlayStation Network account"), keywords: "psn sign in login logout token account konto logg inn" },

    // ---- Account ----
    { page: "account", rowId: "streamerMode", title: QT_TRANSLATE_NOOP("SettingsSearchIndex", "Streamer mode"), keywords: "streamer privacy hide ip personvern" },

    // ---- Advanced ----
    { page: "advanced", rowId: "useTailscale", title: QT_TRANSLATE_NOOP("SettingsSearchIndex", "Use Tailscale when away"), keywords: "tailscale vpn away internet psn remote route borte" },
    { page: "advanced", rowId: "portGuessingEnabled", title: QT_TRANSLATE_NOOP("SettingsSearchIndex", "Force STUN port guessing"), keywords: "stun nat hole punching port guessing psn internet" },
    { page: "advanced", rowId: "rendererBackend", title: QT_TRANSLATE_NOOP("SettingsSearchIndex", "Renderer"), keywords: "vulkan opengl renderer backend" },
    { page: "advanced", rowId: "decoder", title: QT_TRANSLATE_NOOP("SettingsSearchIndex", "Video decoder"), keywords: "decoder hardware d3d11va vulkan cuda software dekoder" },
    { page: "advanced", rowId: "useZeroCopy", title: QT_TRANSLATE_NOOP("SettingsSearchIndex", "Zero copy"), keywords: "zero copy gpu memory d3d11 vulkan bridge interop" },
    { page: "advanced", rowId: "uiMode", title: QT_TRANSLATE_NOOP("SettingsSearchIndex", "Interface size"), keywords: "tv desktop big picture couch size scale" },

    // ---- About ----
    { page: "about", rowId: "checkForUpdates", title: QT_TRANSLATE_NOOP("SettingsSearchIndex", "App updates"), keywords: "update updates upgrade github release download version oppdater oppdatering" },
    { page: "about", rowId: "updateCheckOnStart", title: QT_TRANSLATE_NOOP("SettingsSearchIndex", "Check for updates at start"), keywords: "automatic update notice privacy github daily oppdatering automatisk" },
    { page: "about", rowId: "logDirectory", title: QT_TRANSLATE_NOOP("SettingsSearchIndex", "Log folder"), keywords: "log logs folder directory open" },
    { page: "about", rowId: "logVerbose", title: QT_TRANSLATE_NOOP("SettingsSearchIndex", "Verbose logging"), keywords: "verbose debug log" },
    { page: "about", rowId: "userProfiles", title: QT_TRANSLATE_NOOP("SettingsSearchIndex", "Separate settings sets (per user)"), keywords: "user profiles settings sets switch create delete bruker" },
    { page: "about", rowId: "exportSettings", title: QT_TRANSLATE_NOOP("SettingsSearchIndex", "Export settings"), keywords: "export backup save share file move new pc psn sign-in console" },
    { page: "about", rowId: "importSettings", title: QT_TRANSLATE_NOOP("SettingsSearchIndex", "Import settings"), keywords: "import restore load file" },
    { page: "about", rowId: "restoreDefaults", title: QT_TRANSLATE_NOOP("SettingsSearchIndex", "Restore all defaults"), keywords: "reset defaults factory standard tilbakestill" },
    { page: "about", rowId: "", title: QT_TRANSLATE_NOOP("SettingsSearchIndex", "About and version"), keywords: "about version licence license agpl chiaki credits" }
];
