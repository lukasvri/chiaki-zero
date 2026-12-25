
set(CMAKE_INCLUDE_CURRENT_DIR ON)
set(CMAKE_AUTOMOC ON)
set(CMAKE_AUTORCC ON)

if(APPLE)
	enable_language(OBJCXX)
endif()

find_package(Qt6 6.6 REQUIRED COMPONENTS Core Gui Network Concurrent Svg Qml Quick Widgets)
if(Qt6_VERSION VERSION_GREATER_EQUAL "6.10.0")
	find_package(Qt6 REQUIRED COMPONENTS GuiPrivate)
endif()

find_package(Qt6 COMPONENTS WebEngineQuick)
find_package(Qt6 COMPONENTS DBus)

if(WIN32)
	# NOMINMAX: the fork calls std::min/std::max in units that include <windows.h>; the MSVC SDK
	# (clang-cl builds) would otherwise define min/max macros. MinGW already behaves this way.
	add_definitions(-DWIN32_LEAN_AND_MEAN -DNOMINMAX)
endif()

# Product identity shown to the user (window title, dialogs). The settings store keeps the upstream
# organisation/application name; changing that is a separate decision.
set(CHIAKI_APP_DISPLAY_NAME "Chiaki-Zero" CACHE STRING "User-visible application name")
# Public source repository of this build (shown in About). Empty until the repository exists.
set(CHIAKI_FORK_SOURCE_URL "" CACHE STRING "URL of the public source repository of this build")

set(SOURCE_FILES
	include/exception.h
	src/main.cpp
	include/discoverymanager.h
	src/discoverymanager.cpp
	include/streamsession.h
	src/streamsession.cpp
	include/kbmbindings.h
	src/kbmbindings.cpp
	include/kbminput.h
	src/kbminput.cpp
	include/vibration.h
	include/sessionlog.h
	src/sessionlog.cpp
	include/settings.h
	src/settings.cpp
	include/host.h
	src/host.cpp
	include/deviceplan.h
	src/deviceplan.cpp
	include/playererror.h
	src/playererror.cpp
	include/psnreconnect.h
	src/psnreconnect.cpp
	include/playertext.h
	src/playertext.cpp
	res/resources.qrc
	include/controllermanager.h
	src/controllermanager.cpp
	include/psnaccountid.h
	src/psnaccountid.cpp
	include/psntoken.h
	src/psntoken.cpp
	include/jsonrequester.h
	src/jsonrequester.cpp
	src/qml/qml.qrc
	include/qmlmainwindow.h
	src/qmlmainwindow.cpp
	include/qmlbackend.h
	src/qmlbackend.cpp
	include/adaptivebitrate.h
	src/adaptivebitrate.cpp
	include/appupdater.h
	src/appupdater.cpp
	include/updateinstall.h
	src/updateinstall.cpp
	include/updatenotice.h
	src/updatenotice.cpp
	include/restartenv.h
	src/restartenv.cpp
	include/qmlcontroller.h
	src/qmlcontroller.cpp
	include/qmlsettings.h
	src/qmlsettings.cpp
	include/qmlsvgprovider.h
	src/qmlsvgprovider.cpp
	include/systemdinhibit.h
	src/systemdinhibit.cpp
	include/networkwatch.h
	src/networkwatch.cpp # Wi-Fi mode, router ping (Windows; does nothing elsewhere)
	include/d3d11vkbridge.h
	src/d3d11vkbridge.cpp # D3D11->Vulkan zero-copy (Windows; no-op stubs elsewhere)
	include/framepacer.h
	src/framepacer.cpp # portable (std::thread + monotonic clock)
	include/audioqueue.h
	src/audioqueue.cpp
	src/audioqueuetest.cpp # the simulation it was tuned with
	include/picturelogic.h
	src/picturelogic.cpp
	include/systeminfo.h
	src/systeminfo.cpp # GPU, display and link of this PC for the Settings recommendations
	include/displayrefresh.h
	src/displayrefresh.cpp # Windows implementation; no-op stubs elsewhere
	include/dualsensebthaptics.h
	src/dualsensebthaptics.cpp # SDL_hidapi; stub on SDL < 2.0.18
	include/dualsenseedge.h
	src/dualsenseedge.cpp
	)
set(RESOURCE_FILES "")

if(APPLE)
	list(APPEND RESOURCE_FILES "chiaking.icns")
elseif(WIN32)
	configure_file(
		${CMAKE_CURRENT_SOURCE_DIR}/chiaking.rc.in
		${CMAKE_CURRENT_SOURCE_DIR}/chiaking.rc
		@ONLY)
	list(APPEND RESOURCE_FILES "chiaking.rc")
endif()

if(CHIAKI_ENABLE_STEAMDECK_NATIVE AND LINUX)
	list(APPEND SOURCE_FILES
		include/sdinputcontext.h
		src/sdinputcontext.cpp
	)
endif()

if(APPLE)
	list(APPEND SOURCE_FILES
		res/macos_resources.qrc
		include/macMicPermission.h
		src/macMicPermission.m
		include/macWakeSleep.h
		src/macWakeSleep.cpp
	)
elseif(WIN32)
	list(APPEND SOURCE_FILES
		include/windowsWakeSleep.h
		src/windowsWakeSleep.cpp
		include/intelvpp.h
		src/intelvpp.cpp
		include/frameinterp.h
		src/frameinterp.cpp
		include/rawmouse.h
		src/rawmouse_win.cpp
		include/psnwebview2.h
		src/psnwebview2_win.cpp
	)
endif()

add_executable(chiaki WIN32
		${RESOURCE_FILES}
		${SOURCE_FILES}
)
target_include_directories(chiaki PRIVATE include)
target_compile_definitions(chiaki PRIVATE
	"CHIAKI_APP_DISPLAY_NAME=\"${CHIAKI_APP_DISPLAY_NAME}\""
	"CHIAKI_FORK_SOURCE_URL=\"${CHIAKI_FORK_SOURCE_URL}\"")

add_library(placebo-libav-impl src/libav_impl.c)
target_link_libraries(placebo-libav-impl PkgConfig::LIBPLACEBO FFMPEG::avcodec FFMPEG::avutil FFMPEG::avformat)
target_link_libraries(chiaki PkgConfig::LIBPLACEBO placebo-libav-impl)

target_link_libraries(chiaki chiaki-lib)
if(WIN32)
	target_link_libraries(chiaki d3d11 dxgi winmm avrt user32 ole32)
	target_compile_definitions(chiaki PRIVATE FRAMEINTERP_WITH_FFMPEG)
endif()
if(CHIAKI_ENABLE_CLI)
	add_definitions(-DCHIAKI_ENABLE_CLI)
	target_link_libraries(chiaki chiaki-cli-lib)
endif()

target_link_libraries(chiaki Qt::Core Qt::Gui Qt::GuiPrivate Qt::Network Qt::Concurrent Qt::Svg Qt::Qml Qt::Quick Qt::Widgets)
if (${Qt6DBus_FOUND} AND NOT WIN32)
	target_link_libraries(chiaki Qt::DBus)
if (NOT APPLE)
	target_compile_definitions(chiaki PRIVATE CHIAKI_HAVE_DBUS)
endif()
endif()
if (${Qt6WebEngineQuick_FOUND})
	target_link_libraries(chiaki Qt::WebEngineQuick)
	target_compile_definitions(chiaki PRIVATE CHIAKI_HAVE_WEBENGINE)
endif()
target_link_libraries(chiaki SDL2::SDL2)
if(CHIAKI_ENABLE_SPEEX)
  target_link_libraries(chiaki PkgConfig::SpeexDSP)
  target_compile_definitions(chiaki PRIVATE CHIAKI_GUI_ENABLE_SPEEX)
endif()
if(CHIAKI_GUI_ENABLE_SDL_GAMECONTROLLER)
	target_compile_definitions(chiaki PRIVATE CHIAKI_GUI_ENABLE_SDL_GAMECONTROLLER)
endif()
if(CHIAKI_ENABLE_SETSU)
	target_link_libraries(chiaki setsu)
	target_compile_definitions(chiaki PRIVATE CHIAKI_GUI_ENABLE_SETSU)
endif()
if(CHIAKI_ENABLE_STEAMDECK_NATIVE)
	target_link_libraries(chiaki sdeck)
	target_compile_definitions(chiaki PRIVATE QT_STATICPLUGIN CHIAKI_GUI_ENABLE_STEAMDECK_NATIVE)
endif()
if(CHIAKI_ENABLE_STEAM_SHORTCUT)
	target_link_libraries(chiaki cpp-steam-tools)
	target_compile_definitions(chiaki PRIVATE CHIAKI_GUI_ENABLE_STEAM_SHORTCUT)
endif()
if(NOT CHIAKI_ENABLE_FFMPEG_DECODER)
	message(FATAL_ERROR "Chiaki GUI requires CHIAKI_ENABLE_FFMPEG_DECODER=ON")
endif()
if(APPLE)
	target_link_libraries(chiaki "-framework AVFoundation" "-framework IOKit")
endif()

# set(CMAKE_CXX_FLAGS "${CMAKE_CXX_FLAGS} -fanalyzer")
set_target_properties(chiaki PROPERTIES
		MACOSX_BUNDLE TRUE
		MACOSX_BUNDLE_INFO_PLIST "${CMAKE_CURRENT_SOURCE_DIR}/MacOSXBundleInfo.plist.in"
		MACOSX_BUNDLE_BUNDLE_NAME chiaki-ng
		MACOSX_BUNDLE_BUNDLE_VERSION ${CHIAKI_VERSION}
		MACOSX_BUNDLE_COPYRIGHT "thestr4ng3r (AGPLv3)"
		MACOSX_BUNDLE_GUI_IDENTIFIER "org.streetpea.chiaking"
		MACOSX_BUNDLE_ICON_FILE chiaking.icns
		RESOURCE "${RESOURCE_FILES}")

install(TARGETS chiaki
		RUNTIME DESTINATION bin
		BUNDLE DESTINATION bin)
install(FILES chiaking.desktop DESTINATION share/applications)
install(FILES chiaking.png DESTINATION share/icons/hicolor/512x512/apps)
install(FILES io.github.streetpea.Chiaki4deck.appdata.xml DESTINATION share/metainfo)
