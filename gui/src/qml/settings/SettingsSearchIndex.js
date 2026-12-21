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
    { page: "stream", rowId: "copyLocation", title: QT_TRANSLATE_NOOP("SettingsSearchIndex", "Copy settings to Home / Away"), keywords: "kopier copy home away hjemme borte" },
    { page: "stream", rowId: "fps", title: QT_TRANSLATE_NOOP("SettingsSearchIndex", "Frame rate"), keywords: "fps 30 60 framerate bildefrekvens" },
    { page: "stream", rowId: "bitrate", title: QT_TRANSLATE_NOOP("SettingsSearchIndex", "Maximum bitrate"), keywords: "mbps bandwidth bitrate båndbredde bithastighet speed" },
    { page: "stream", rowId: "codec", title: QT_TRANSLATE_NOOP("SettingsSearchIndex", "Video codec"), keywords: "h264 h265 hevc hdr codec kodek format" },
    { page: "stream", rowId: "resolution", title: QT_TRANSLATE_NOOP("SettingsSearchIndex", "Resolution"), keywords: "720p 1080p 1440p 4k oppløsning ps5" },
    { page: "stream", rowId: "autoBitrate", title: QT_TRANSLATE_NOOP("SettingsSearchIndex", "Adaptive bitrate"), keywords: "auto bitrate packet loss adaptive adaptiv pakketap automatisk forget glem quality" },
    { page: "stream", rowId: "disconnectAction", title: QT_TRANSLATE_NOOP("SettingsSearchIndex", "When you disconnect"), keywords: "disconnect rest mode sleep standby quit hvilemodus" },
    { page: "stream", rowId: "wifiDroppedNotif", title: QT_TRANSLATE_NOOP("SettingsSearchIndex", "Weak Wi-Fi warning"), keywords: "wifi wlan dropped packets warning trådløst advarsel" },
    { page: "stream", rowId: "suspendAction", title: QT_TRANSLATE_NOOP("SettingsSearchIndex", "When the computer goes to sleep"), keywords: "suspend sleep rest mode hibernate dvale" },
    { page: "stream", rowId: "resolutionPs4", title: QT_TRANSLATE_NOOP("SettingsSearchIndex", "PS4 resolution, frame rate and bitrate"), keywords: "ps4 pro 720p 1080p fps bitrate" },

    // ---- Picture ----
    { page: "picture", rowId: "upscaling", title: QT_TRANSLATE_NOOP("SettingsSearchIndex", "Upscaling"), keywords: "oppskalering skalering upscaler scaler picture profile render preset rcas sharpening fast balanced best bilde skarphet" },
    { page: "picture", rowId: "upscaleSharpness", title: QT_TRANSLATE_NOOP("SettingsSearchIndex", "Sharpness"), keywords: "sharpness sharpen sharp soft blurry oversharp rcas balanced upscaling skarpheit skarphet skarp uskarp chiaki_exp_upscale_sharpness" },
    { page: "picture", rowId: "sharpenMode", title: QT_TRANSLATE_NOOP("SettingsSearchIndex", "Detail filter"), keywords: "sharpen detail filter zerowave classic rcas super resolution skarphetsfilter filter" },
    { page: "picture", rowId: "balancedUpscaler", title: QT_TRANSLATE_NOOP("SettingsSearchIndex", "Scaling style"), keywords: "scaling style filter upscaler smooth crisp soft spline16 lanczos ewa skaleringsfilter" },
    { page: "picture", rowId: "customRenderer", title: QT_TRANSLATE_NOOP("SettingsSearchIndex", "Custom picture settings"), keywords: "libplacebo placebo custom fsr fsrcnnx deband tone mapping renderer" },
    { page: "picture", rowId: "intelVsrMode", title: QT_TRANSLATE_NOOP("SettingsSearchIndex", "Intel Super Resolution"), keywords: "intel vsr super resolution ai upscaling arc" },
    { page: "picture", rowId: "intelDenoise", title: QT_TRANSLATE_NOOP("SettingsSearchIndex", "Intel noise reduction"), keywords: "intel denoise noise støy vpp" },
    { page: "picture", rowId: "intelSharpen", title: QT_TRANSLATE_NOOP("SettingsSearchIndex", "Intel sharpening"), keywords: "intel sharpen sharpness skarphet vpp" },
    { page: "picture", rowId: "smoothFrames", title: QT_TRANSLATE_NOOP("SettingsSearchIndex", "Smooth 30 → 60 fps"), keywords: "smooth interpolation frame generation 30 60 fps motion" },
    { page: "picture", rowId: "windowType", title: QT_TRANSLATE_NOOP("SettingsSearchIndex", "Window mode"), keywords: "fullscreen window zoom stretch fullskjerm vindu" },
    { page: "picture", rowId: "customResolution", title: QT_TRANSLATE_NOOP("SettingsSearchIndex", "Custom window size"), keywords: "custom resolution width height window size" },
    { page: "picture", rowId: "fullscreenDoubleClick", title: QT_TRANSLATE_NOOP("SettingsSearchIndex", "Fullscreen on double click"), keywords: "double click fullscreen f11" },
    { page: "picture", rowId: "hideCursor", title: QT_TRANSLATE_NOOP("SettingsSearchIndex", "Hide the mouse pointer"), keywords: "cursor mouse pointer hide" },
    { page: "picture", rowId: "vSync", title: QT_TRANSLATE_NOOP("SettingsSearchIndex", "VSync"), keywords: "vsync vertical sync tearing" },
    { page: "picture", rowId: "matchRefresh", title: QT_TRANSLATE_NOOP("SettingsSearchIndex", "Match display refresh rate"), keywords: "refresh rate hz 144 120 60 monitor oppdateringsfrekvens" },
    { page: "picture", rowId: "statsLevel", title: QT_TRANSLATE_NOOP("SettingsSearchIndex", "Stream statistics"), keywords: "stats statistics overlay latency f2 statistikk" },
    { page: "picture", rowId: "showStreamHints", title: QT_TRANSLATE_NOOP("SettingsSearchIndex", "Show tips when a stream starts"), keywords: "hints tips toast keys" },
    { page: "picture", rowId: "hdrTarget", title: QT_TRANSLATE_NOOP("SettingsSearchIndex", "HDR display target"), keywords: "hdr display target primaries transfer peak nits contrast" },
    { page: "picture", rowId: "framePacing", title: QT_TRANSLATE_NOOP("SettingsSearchIndex", "Frame pacing"), keywords: "pacing pacer stutter jitter hakking smooth timing" },
    { page: "picture", rowId: "pacerHoldUs", title: QT_TRANSLATE_NOOP("SettingsSearchIndex", "Pacer hold time"), keywords: "pacer hold jitter buffer smoothing" },
    { page: "picture", rowId: "balancedDeband", title: QT_TRANSLATE_NOOP("SettingsSearchIndex", "Remove banding"), keywords: "deband banding stripes stripar himmel sky dark mørk gradient" },

    // ---- Sound ----
    { page: "sound", rowId: "audioOutDevice", title: QT_TRANSLATE_NOOP("SettingsSearchIndex", "Output device"), keywords: "speaker headphones audio output lyd høyttaler" },
    { page: "sound", rowId: "audioVolume", title: QT_TRANSLATE_NOOP("SettingsSearchIndex", "Volume"), keywords: "volume loudness volum lyd" },
    { page: "sound", rowId: "audioLowLatency", title: QT_TRANSLATE_NOOP("SettingsSearchIndex", "Low-latency audio"), keywords: "audio latency delay sync lyd forsinkelse sound" },
    { page: "sound", rowId: "audioBufferSize", title: QT_TRANSLATE_NOOP("SettingsSearchIndex", "Audio buffer"), keywords: "audio buffer crackle ms sound" },
    { page: "sound", rowId: "audioInDevice", title: QT_TRANSLATE_NOOP("SettingsSearchIndex", "Microphone input device"), keywords: "mic microphone input voice chat mikrofon" },
    { page: "sound", rowId: "startMicUnmuted", title: QT_TRANSLATE_NOOP("SettingsSearchIndex", "Microphone on at start"), keywords: "mic unmuted mute microphone" },
    { page: "sound", rowId: "speechProcessing", title: QT_TRANSLATE_NOOP("SettingsSearchIndex", "Speech processing"), keywords: "speex noise suppression echo cancellation" },
    { page: "sound", rowId: "noiseSuppressLevel", title: QT_TRANSLATE_NOOP("SettingsSearchIndex", "Noise to suppress"), keywords: "noise suppression db" },
    { page: "sound", rowId: "echoSuppressLevel", title: QT_TRANSLATE_NOOP("SettingsSearchIndex", "Echo to suppress"), keywords: "echo cancellation db" },

    // ---- Controller ----
    { page: "controller", rowId: "rumbleHapticsIntensity", title: QT_TRANSLATE_NOOP("SettingsSearchIndex", "Rumble strength"), keywords: "rumble vibration haptics vibrasjon" },
    { page: "controller", rowId: "hapticOverride", title: QT_TRANSLATE_NOOP("SettingsSearchIndex", "Haptics intensity"), keywords: "haptics dualsense intensity strength" },
    { page: "controller", rowId: "btHaptics", title: QT_TRANSLATE_NOOP("SettingsSearchIndex", "DualSense haptics over Bluetooth"), keywords: "bluetooth bt haptics dualsense wireless trådløs" },
    { page: "controller", rowId: "btHapticsGain", title: QT_TRANSLATE_NOOP("SettingsSearchIndex", "Bluetooth haptics strength"), keywords: "bluetooth bt haptics gain strength" },
    { page: "controller", rowId: "touchpadClicksOnly", title: QT_TRANSLATE_NOOP("SettingsSearchIndex", "Touchpad: clicks only"), keywords: "touchpad touch tap swipe click press berøring flate styreflate dualsense" },
    { page: "controller", rowId: "rumbleEvents", title: QT_TRANSLATE_NOOP("SettingsSearchIndex", "Game rumble events"), keywords: "rumble events haptics game" },
    { page: "controller", rowId: "hapticGate", title: QT_TRANSLATE_NOOP("SettingsSearchIndex", "Rumble from haptics: threshold"), keywords: "haptic gate threshold rumble haptics" },
    { page: "controller", rowId: "streamMenuEnabled", title: QT_TRANSLATE_NOOP("SettingsSearchIndex", "Stream menu button combo"), keywords: "stream menu shortcut combo f1 ctrl+o" },
    { page: "controller", rowId: "streamMenuShortcut", title: QT_TRANSLATE_NOOP("SettingsSearchIndex", "Stream menu combo buttons"), keywords: "stream menu l1 r1 l3 r3 shortcut" },
    { page: "controller", rowId: "dpadTouchEnabled", title: QT_TRANSLATE_NOOP("SettingsSearchIndex", "D-pad touchpad emulation"), keywords: "dpad touchpad touch swipe emulation" },
    { page: "controller", rowId: "dpadTouchIncrement", title: QT_TRANSLATE_NOOP("SettingsSearchIndex", "Touch swipe step"), keywords: "dpad touch increment mm" },
    { page: "controller", rowId: "dpadTouchShortcut", title: QT_TRANSLATE_NOOP("SettingsSearchIndex", "D-pad normal / touch combo"), keywords: "dpad touch shortcut combo" },
    { page: "controller", rowId: "buttonsByPosition", title: QT_TRANSLATE_NOOP("SettingsSearchIndex", "Buttons by position"), keywords: "nintendo xbox layout position label" },
    { page: "controller", rowId: "allowJoystickBackgroundEvents", title: QT_TRANSLATE_NOOP("SettingsSearchIndex", "Controller works in the background"), keywords: "background focus controller joystick" },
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
    { page: "keyboardMouse", rowId: "mouseYRatio", title: QT_TRANSLATE_NOOP("SettingsSearchIndex", "Vertical speed"), keywords: "mouse vertical y ratio speed" },
    { page: "keyboardMouse", rowId: "mouseCurve", title: QT_TRANSLATE_NOOP("SettingsSearchIndex", "Response curve"), keywords: "mouse curve acceleration linear accelerated" },
    { page: "keyboardMouse", rowId: "mouseBoost", title: QT_TRANSLATE_NOOP("SettingsSearchIndex", "Flick boost"), keywords: "mouse flick boost fast turn acceleration speed" },
    { page: "keyboardMouse", rowId: "mouseSmoothing", title: QT_TRANSLATE_NOOP("SettingsSearchIndex", "Mouse smoothing"), keywords: "mouse smoothing smooth choppy stutter jitter polling rate glatt hakkete" },
    { page: "keyboardMouse", rowId: "mouseAntiDeadzone", title: QT_TRANSLATE_NOOP("SettingsSearchIndex", "Anti-deadzone"), keywords: "mouse anti deadzone dead zone stick" },
    { page: "keyboardMouse", rowId: "mouseInvertY", title: QT_TRANSLATE_NOOP("SettingsSearchIndex", "Invert vertical"), keywords: "mouse invert y vertical inverted" },
    { page: "keyboardMouse", rowId: "mouseAutoCapture", title: QT_TRANSLATE_NOOP("SettingsSearchIndex", "Capture mouse on click"), keywords: "mouse capture click lock cursor" },
    { page: "keyboardMouse", rowId: "kbmWalkScale", title: QT_TRANSLATE_NOOP("SettingsSearchIndex", "Walk speed"), keywords: "walk speed slow move keyboard" },
    { page: "keyboardMouse", rowId: "mouseTestArea", title: QT_TRANSLATE_NOOP("SettingsSearchIndex", "Mouse test area"), keywords: "mouse test try aim area" },
    { page: "keyboardMouse", rowId: "kbmVehicleToggle", title: QT_TRANSLATE_NOOP("SettingsSearchIndex", "Toggle vehicle controls"), keywords: "vehicle car drive driving caps lock toggle layer bil kjøre kjøretøy" },
    { page: "keyboardMouse", rowId: "kbmVehicleAutoSwitch", title: QT_TRANSLATE_NOOP("SettingsSearchIndex", "Switch automatically when entering / exiting a vehicle"), keywords: "vehicle car enter exit triangle automatic auto switch bil automatisk" },
    { page: "keyboardMouse", rowId: "kbmBindingLayer", title: QT_TRANSLATE_NOOP("SettingsSearchIndex", "Vehicle key bindings"), keywords: "vehicle car driving keys bindings layer on foot accelerate brake handbrake bil taster" },
    { page: "keyboardMouse", rowId: "mouseTouchEnabled", title: QT_TRANSLATE_NOOP("SettingsSearchIndex", "Mouse as touchpad"), keywords: "mouse touchpad touch click" },
    { page: "keyboardMouse", rowId: "ps5KeyboardTyping", title: QT_TRANSLATE_NOOP("SettingsSearchIndex", "Type into PS5 text fields"), keywords: "ps5 keyboard typing text input search tastatur skrive" },

    // ---- Consoles / Account ----
    { page: "consoles", rowId: "", title: QT_TRANSLATE_NOOP("SettingsSearchIndex", "Consoles"), keywords: "ps5 ps4 console register add wake hidden unhide delete auto connect konsoll" },
    { page: "consoles", rowId: "discoveryEnabled", title: QT_TRANSLATE_NOOP("SettingsSearchIndex", "Search the local network automatically"), keywords: "discovery search automatic lan find" },
    { page: "account", rowId: "", title: QT_TRANSLATE_NOOP("SettingsSearchIndex", "PlayStation Network account"), keywords: "psn sign in login logout token account konto logg inn" },
    { page: "account", rowId: "psnAccountId", title: QT_TRANSLATE_NOOP("SettingsSearchIndex", "Account ID"), keywords: "psn account id base64 konto" },

    // ---- Account ----
    { page: "account", rowId: "streamerMode", title: QT_TRANSLATE_NOOP("SettingsSearchIndex", "Streamer mode"), keywords: "streamer privacy hide ip personvern" },

    // ---- Advanced ----
    { page: "advanced", rowId: "packetLossReportedMax", title: QT_TRANSLATE_NOOP("SettingsSearchIndex", "Packet loss reported to the PS5"), keywords: "packet loss reported max pakketap network tuning nettverk" },
    { page: "advanced", rowId: "iDROnFECFailureEnabled", title: QT_TRANSLATE_NOOP("SettingsSearchIndex", "Request a new keyframe"), keywords: "idr keyframe fec failure smearing repair" },
    { page: "advanced", rowId: "portGuessingEnabled", title: QT_TRANSLATE_NOOP("SettingsSearchIndex", "Force STUN port guessing"), keywords: "stun nat hole punching port guessing psn internet" },
    { page: "advanced", rowId: "portGuessCount", title: QT_TRANSLATE_NOOP("SettingsSearchIndex", "Port guess count"), keywords: "port guess count nat stun" },
    { page: "advanced", rowId: "portGuessSocketCount", title: QT_TRANSLATE_NOOP("SettingsSearchIndex", "Socket count"), keywords: "port guess socket count nat stun" },
    { page: "advanced", rowId: "rendererBackend", title: QT_TRANSLATE_NOOP("SettingsSearchIndex", "Renderer"), keywords: "vulkan opengl renderer backend" },
    { page: "advanced", rowId: "directFrameMapping", title: QT_TRANSLATE_NOOP("SettingsSearchIndex", "Frame delivery"), keywords: "direct mapping frame queue" },
    { page: "advanced", rowId: "placeboFrameMixer", title: QT_TRANSLATE_NOOP("SettingsSearchIndex", "Frame mixer"), keywords: "frame mixer oversample hermite linear cubic" },
    { page: "advanced", rowId: "vulkanDeferredSwap", title: QT_TRANSLATE_NOOP("SettingsSearchIndex", "Vulkan deferred swap"), keywords: "vulkan swap present deferred" },
    { page: "advanced", rowId: "decoder", title: QT_TRANSLATE_NOOP("SettingsSearchIndex", "Video decoder"), keywords: "decoder hardware d3d11va vulkan cuda software dekoder" },
    { page: "advanced", rowId: "useZeroCopy", title: QT_TRANSLATE_NOOP("SettingsSearchIndex", "Zero copy"), keywords: "zero copy gpu memory" },
    { page: "advanced", rowId: "d3d11VkBridge", title: QT_TRANSLATE_NOOP("SettingsSearchIndex", "Direct3D 11 → Vulkan bridge"), keywords: "d3d11 vulkan bridge interop" },
    { page: "advanced", rowId: "vulkanDecodeMode", title: QT_TRANSLATE_NOOP("SettingsSearchIndex", "Vulkan video decoding"), keywords: "vulkan decode intel always never" },
    { page: "advanced", rowId: "uiMode", title: QT_TRANSLATE_NOOP("SettingsSearchIndex", "Interface size"), keywords: "tv desktop big picture couch size scale" },
    { page: "advanced", rowId: "showPs4Settings", title: QT_TRANSLATE_NOOP("SettingsSearchIndex", "Show PS4 settings"), keywords: "ps4 show hide" },
    { page: "advanced", rowId: "audioVideoDisabled", title: QT_TRANSLATE_NOOP("SettingsSearchIndex", "Debug: audio or video turned off"), keywords: "disable audio video debug" },

    // ---- About ----
    { page: "about", rowId: "checkForUpdates", title: QT_TRANSLATE_NOOP("SettingsSearchIndex", "App updates"), keywords: "update updates upgrade github release download version oppdater oppdatering" },
    { page: "about", rowId: "updateCheckOnStart", title: QT_TRANSLATE_NOOP("SettingsSearchIndex", "Check for updates at start"), keywords: "automatic update notice privacy github daily oppdatering automatisk" },
    { page: "about", rowId: "updateRepo", title: QT_TRANSLATE_NOOP("SettingsSearchIndex", "GitHub repository"), keywords: "update repo github url oppdatering" },
    { page: "about", rowId: "logDirectory", title: QT_TRANSLATE_NOOP("SettingsSearchIndex", "Log folder"), keywords: "log logs folder directory open" },
    { page: "about", rowId: "logVerbose", title: QT_TRANSLATE_NOOP("SettingsSearchIndex", "Verbose logging"), keywords: "verbose debug log" },
    { page: "about", rowId: "logSanitize", title: QT_TRANSLATE_NOOP("SettingsSearchIndex", "Sanitize logs"), keywords: "sanitize privacy log" },
    { page: "about", rowId: "userProfiles", title: QT_TRANSLATE_NOOP("SettingsSearchIndex", "Separate settings sets (per user)"), keywords: "user profiles settings sets switch create delete bruker" },
    { page: "about", rowId: "exportSettings", title: QT_TRANSLATE_NOOP("SettingsSearchIndex", "Export settings"), keywords: "export backup save share file" },
    { page: "about", rowId: "exportSettingsPrivate", title: QT_TRANSLATE_NOOP("SettingsSearchIndex", "Export with sign-in and consoles"), keywords: "export backup save file move new pc psn console" },
    { page: "about", rowId: "importSettings", title: QT_TRANSLATE_NOOP("SettingsSearchIndex", "Import settings"), keywords: "import restore load file" },
    { page: "about", rowId: "showWelcome", title: QT_TRANSLATE_NOOP("SettingsSearchIndex", "Show the welcome screen again"), keywords: "welcome onboarding first start guide" },
    { page: "about", rowId: "restoreDefaults", title: QT_TRANSLATE_NOOP("SettingsSearchIndex", "Restore all defaults"), keywords: "reset defaults factory standard tilbakestill" },
    { page: "about", rowId: "", title: QT_TRANSLATE_NOOP("SettingsSearchIndex", "About and version"), keywords: "about version licence license agpl chiaki credits" }
];
