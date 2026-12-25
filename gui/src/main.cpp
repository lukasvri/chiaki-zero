
// Use the native entry point instead of SDL's WinMain wrapper.
#ifdef CHIAKI_GUI_ENABLE_SDL_GAMECONTROLLER
#ifndef SDL_MAIN_HANDLED
#define SDL_MAIN_HANDLED
#endif
#endif
#ifdef main
#undef main
#endif

// ugly workaround because Windows does weird things and ENOTIME
int real_main(int argc, char *argv[]);
int main(int argc, char *argv[]) { return real_main(argc, argv); }

#include <streamsession.h>
#include <settings.h>
#include <adaptivebitrate.h>
#include <audioqueue.h>
#include <framepacer.h>
#include <picturelogic.h>
#include <host.h>
#include <deviceplan.h>
#include <dualsenseedge.h>
#include <playererror.h>
#include <psnreconnect.h>
#include <playertext.h>
#include <controllermanager.h>
#include <discoverymanager.h>
#include <networkwatch.h>
#include <qmlmainwindow.h>
#include <qmlbackend.h>
#include <appupdater.h>
#include <updateinstall.h>
#include <updatenotice.h>
#include <QApplication>
#include <QElapsedTimer>
#include <QKeyEvent>
#include <QMouseEvent>
#include <QQmlComponent>
#include <QQmlEngine>
#include <QtTypes>

#ifdef CHIAKI_ENABLE_CLI
#include <chiaki-cli.h>
#endif

#include <chiaki/session.h>
#include <chiaki/regist.h>
#include <chiaki/base64.h>
#include <chiaki/launchspec.h>

#include <QDir>
#include <QFileInfo>

#include <stdio.h>
#include <string.h>
#include <memory>

#ifdef CHIAKI_HAVE_WEBENGINE
#include <QtWebEngineQuick>
#endif

#include <QCommandLineParser>
#if defined(_WIN32)
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <timeapi.h>
#endif
#include <QMap>
#include <QSurfaceFormat>

Q_DECLARE_METATYPE(ChiakiLogLevel)
Q_DECLARE_METATYPE(ChiakiRegistEventType)

#if defined(CHIAKI_GUI_ENABLE_STEAMDECK_NATIVE) && defined(Q_OS_LINUX)
#include <QtPlugin>
Q_IMPORT_PLUGIN(SDInputContextPlugin)
#endif

#ifdef CHIAKI_ENABLE_CLI
struct CLICommand
{
	int (*cmd)(ChiakiLog *log, int argc, char *argv[]);
};

static const QMap<QString, CLICommand> cli_commands = {
	{ "discover", { chiaki_cli_cmd_discover } },
	{ "wakeup", { chiaki_cli_cmd_wakeup } }
};
#endif

int RunStream(QGuiApplication &app, const StreamSessionConnectInfo &connect_info);
int RunMain(QGuiApplication &app, Settings *settings, bool exit_app_on_stream_exit);

#if defined(Q_OS_WIN)
// Called by libchiaki at the start of each of its threads. They used to run at normal priority, below
// the decode/pacer/render threads, so background load could delay packet receive, FEC, decrypt and
// controller sends on this hybrid-core laptop. Not TIME_CRITICAL: a FEC/decrypt burst must not starve
// the FramePacer (TIME_CRITICAL) or the GUI.
static void chiaki_thread_priority_cb(ChiakiThreadName name, void *)
{
	int prio;
	switch(name)
	{
		case CHIAKI_THREAD_NAME_TAKION:
		case CHIAKI_THREAD_NAME_FEEDBACK:
			prio = THREAD_PRIORITY_HIGHEST;
			break;
		case CHIAKI_THREAD_NAME_TAKION_SEND:
		case CHIAKI_THREAD_NAME_RUDP_SEND:
		case CHIAKI_THREAD_NAME_CONGESTION:
		case CHIAKI_THREAD_NAME_GKCRYPT:
		case CHIAKI_THREAD_NAME_CTRL:
			prio = THREAD_PRIORITY_ABOVE_NORMAL;
			break;
		default:
			return;
	}
	SetThreadPriority(GetCurrentThread(), prio);
}
#endif

#if defined(Q_OS_WIN)
static void SetQmlImportPath()
{
	// Not argv[0]: characters outside the PC's code page are lost in it, and the app did not start from such a folder
	const QString import_path = QFileInfo(AppExePath()).absolutePath() + "/qml";
	_wputenv_s(L"QML_IMPORT_PATH", import_path.toStdWString().c_str());
}
#endif

// --check-start: whether this exe starts with the DLLs, Qt plugins and QML modules beside it. The updater runs it on a
// downloaded version before it replaces anything, so every release has to keep it. It has to work on any player's PC:
// no settings, window, network or audio, and nothing that depends on timing.
static int CheckStart(int argc, char *argv[])
{
#if defined(Q_OS_WIN)
	SetQmlImportPath();
#endif
	qputenv("QML_DISABLE_DISK_CACHE", "1");
	QGuiApplication app(argc, argv);
	QQmlEngine engine;
	QQmlComponent component(&engine);
	// The modules that gui/src/qml imports, and no others: the package has only those (test/qml/systemadvice.test.mjs)
	component.setData("import QtQuick\nimport QtQuick.Window\nimport QtQuick.Layouts\nimport QtQuick.Templates\n"
		"import QtQuick.Controls\nimport QtQuick.Controls.impl\nimport QtQuick.Controls.Material\n"
		"QtObject {}", QUrl());
	const std::unique_ptr<QObject> object(component.create());
	if(!object)
	{
		fprintf(stderr, "%s\n", qPrintable(component.errorString()));
		return 1;
	}
	printf("%s\n", CHIAKI_VERSION);
	fflush(stdout);
	return 0;
}

int real_main(int argc, char *argv[])
{
	if(argc == 2 && QByteArray(argv[1]) == "--test-stream-profiles")
	{
		QCoreApplication app(argc, argv);
		// One per line, and every one runs even if an earlier one failed
		bool ok = true;
		ok &= Settings::HomeAwaySelfTest();
		ok &= AbrSelfTest();
		ok &= FramePacerSelfTest();
		ok &= AudioQueueSelfTest();
		ok &= PictureSelfTest();
		ok &= Settings::DecoderSelfTest();
		ok &= Settings::ImportSelfTest();
		ok &= Settings::FixedSettingsSelfTest();
		ok &= SessionLogSelfTest();
		ok &= UpdateInstallSelfTest();
		ok &= UpdateNoticeSelfTest();
		ok &= AppUpdater::SelfTest();
		ok &= PlayerTextSelfTest();
		ok &= PlayerErrorSelfTest();
		ok &= DevicePlanSelfTest();
		ok &= DualSenseEdgeSelfTest();
		ok &= DiscoverySelfTest();
		ok &= NetworkWatchSelfTest();
		ok &= PsnReconnectSelfTest();
		return ok ? 0 : 1;
	}
	if(argc == 2 && QByteArray(argv[1]) == "--check-start")
		return CheckStart(argc, argv);
	if(RecoverInterruptedUpdate(argc, argv))
		return 0;
	qRegisterMetaType<DiscoveryHost>();
	qRegisterMetaType<RegisteredHost>();
	qRegisterMetaType<HostMAC>();
	qRegisterMetaType<ChiakiQuitReason>();
	qRegisterMetaType<ChiakiRegistEventType>();
	qRegisterMetaType<ChiakiLogLevel>();

	QGuiApplication::setOrganizationName(InTestStore() ? "ChiakiSelfTest" : "Chiaki");
	QGuiApplication::setApplicationName("Chiaki");
	if(InTestStore() && !PrepareTestStore())
	{
		fprintf(stderr, "Could not prepare the test store\n");
		return 1;
	}
	QGuiApplication::setApplicationVersion(CHIAKI_VERSION);
	QGuiApplication::setApplicationDisplayName(AppDisplayName());
	{
		// chiaki_exp.txt: one location for the GUI (QmlSettings) and the library (needs the names above).
		const QString exp_file = ExperimentFilePath();
		if(!exp_file.isEmpty())
			chiaki_exp_set_file(QDir::toNativeSeparators(exp_file).toUtf8().constData());
	}
#if defined(Q_OS_MACOS)
	// Use a plain CAMetalLayer for Vulkan windows. Qt's own layer presents in step with each
	// live resize, but our swapchain presents from the render thread, so every resize step
	// stalled and resizing the window became very slow.
	qputenv("QT_MTL_NO_TRANSACTION", "1");
	// The Vulkan loader also reads Homebrew's driver folder, so with Homebrew's molten-vk installed
	// the app loaded a second MoltenVK beside its own and listed every GPU twice. Use only the
	// bundled one. Setting any of these variables yourself keeps your choice.
	const QString moltenvk_icd = QFileInfo(QString::fromLocal8Bit(argv[0])).canonicalPath()
		+ "/../Resources/vulkan/icd.d/MoltenVK_icd.json";
	if(QFileInfo::exists(moltenvk_icd) && !qEnvironmentVariableIsSet("VK_DRIVER_FILES")
		&& !qEnvironmentVariableIsSet("VK_ICD_FILENAMES") && !qEnvironmentVariableIsSet("VK_LOADER_DRIVERS_SELECT")
		&& !qEnvironmentVariableIsSet("VK_LOADER_DRIVERS_DISABLE"))
		qputenv("VK_DRIVER_FILES", QFileInfo(moltenvk_icd).canonicalFilePath().toUtf8());
#endif
#if defined(Q_OS_LINUX)
	if(qEnvironmentVariableIsSet("FLATPAK_ID"))
		QGuiApplication::setDesktopFileName(qEnvironmentVariable("FLATPAK_ID"));
	else
#endif
		QGuiApplication::setDesktopFileName("chiaki-ng");

	qputenv("QTWEBENGINE_CHROMIUM_FLAGS", "--disable-gpu");
#if defined(Q_OS_WIN)
	SetQmlImportPath();
	// Microsoft's OpenCL, OpenGL and Vulkan Compatibility Pack adds the Dozen driver (Vulkan on
	// D3D12) beside the GPU's own, and loading it can crash the app even when it isn't used. Where
	// Dozen is the only Vulkan driver, Vulkan then finds no device and chiaki-ng uses OpenGL,
	// which the pack also provides. Setting either variable yourself keeps your choice.
	if(!qEnvironmentVariableIsSet("VK_LOADER_DRIVERS_DISABLE") && !qEnvironmentVariableIsSet("VK_LOADER_DRIVERS_SELECT"))
		qputenv("VK_LOADER_DRIVERS_DISABLE", "*dzn*");
	// 1 ms timer resolution for the whole app (as games do): network, decode and frame pacing waits
	// otherwise round up to Windows' default 15.6 ms tick. Released automatically on exit.
	timeBeginPeriod(1);
	// Keep Windows from throttling this process with "power throttling" (EcoQoS) when the window
	// is in the background or the laptop is on battery saver.
	PROCESS_POWER_THROTTLING_STATE throttling = {};
	throttling.Version = PROCESS_POWER_THROTTLING_CURRENT_VERSION;
	throttling.ControlMask = PROCESS_POWER_THROTTLING_EXECUTION_SPEED;
	throttling.StateMask = 0;
	SetProcessInformation(GetCurrentProcess(), ProcessPowerThrottling, &throttling, sizeof(throttling));
	SetPriorityClass(GetCurrentProcess(), ABOVE_NORMAL_PRIORITY_CLASS);
	chiaki_thread_set_affinity_cb(chiaki_thread_priority_cb, nullptr);
#endif
#if defined(Q_OS_WIN) || defined(Q_OS_LINUX)
	qputenv("ANV_VIDEO_DECODE", "1");
	qputenv("RADV_PERFTEST", "video_decode");
#endif
#ifdef CHIAKI_GUI_ENABLE_STEAMDECK_NATIVE
	if (qEnvironmentVariableIsSet("SteamDeck"))
		qputenv("QT_IM_MODULE", "sdinput");
#endif

	ChiakiErrorCode err = chiaki_lib_init();
	if(err != CHIAKI_ERR_SUCCESS)
	{
		fprintf(stderr, "Chiaki lib init failed: %s\n", chiaki_error_string(err));
		return 1;
	}

    SDL_SetHint(SDL_HINT_APP_NAME, "chiaki-ng");

	if(SDL_Init(SDL_INIT_AUDIO) < 0)
	{
		fprintf(stderr, "SDL Audio init failed: %s\n", SDL_GetError());
		return 1;
	}

	QGuiApplication::setAttribute(Qt::AA_ShareOpenGLContexts);
#ifdef CHIAKI_HAVE_WEBENGINE
	QtWebEngineQuick::initialize();
#endif
	QApplication app(argc, argv);

#ifdef Q_OS_MACOS
	QGuiApplication::setWindowIcon(QIcon(":/icons/chiaking_macos.svg"));
#else
	QGuiApplication::setWindowIcon(QIcon(":/icons/chiaking.svg"));
#endif

	QCommandLineParser parser;
	parser.setOptionsAfterPositionalArgumentsMode(QCommandLineParser::ParseAsPositionalArguments);
	parser.addHelpOption();
	
	QStringList cmds;
	cmds.append("stream");
	cmds.append("list");
#ifdef CHIAKI_ENABLE_CLI
	cmds.append(cli_commands.keys());
#endif

	parser.addPositionalArgument("command", cmds.join(", "));
	parser.addPositionalArgument("nickname", "Needed for stream command to get credentials for connecting. "
			"Use 'list' to get the nickname.");
	parser.addPositionalArgument("host", "Address to connect to (when using the stream command).");

	QCommandLineOption profile_option("profile", "", "profile", "Configuration profile");
	parser.addOption(profile_option);

	QCommandLineOption stream_exit_option("exit-app-on-stream-exit", "Exit the GUI application when the stream session ends.");
	parser.addOption(stream_exit_option);

	QCommandLineOption regist_key_option("registkey", "", "registkey");
	parser.addOption(regist_key_option);

	QCommandLineOption morning_option("morning", "", "morning");
	parser.addOption(morning_option);

	QCommandLineOption fullscreen_option("fullscreen", "Start window in fullscreen mode [maintains aspect ratio, adds black bars to fill unsused parts of screen if applicable] (only for use with stream command).");
	parser.addOption(fullscreen_option);

	QCommandLineOption dualsense_option("dualsense", "Enable DualSense haptics and adaptive triggers (PS5 and DualSense connected via USB only).");
	parser.addOption(dualsense_option);

	QCommandLineOption zoom_option("zoom", "Start window in fullscreen zoomed in to fit screen [maintains aspect ratio, cutting off edges of image to fill screen] (only for use with stream command)");
	parser.addOption(zoom_option);

	QCommandLineOption stretch_option("stretch", "Start window in fullscreen stretched to fit screen [distorts aspect ratio to fill screen] (only for use with stream command).");
	parser.addOption(stretch_option);

	QCommandLineOption passcode_option("passcode", "Automatically send your PlayStation login passcode (only affects users with a login passcode set on their PlayStation console).", "passcode");
	parser.addOption(passcode_option);

	QCommandLineOption opengl_option("opengl", "Switch the renderer to OpenGL from now on, for systems where Vulkan shows a blank window or crashes (switch back under Settings > Advanced > Renderer).");
	parser.addOption(opengl_option);

	parser.process(app);
	QStringList args = parser.positionalArguments();

	Settings settings(parser.isSet(profile_option) ? parser.value(profile_option) : QString());
	bool exit_app_on_stream_exit = parser.isSet(stream_exit_option);
	if(parser.isSet(profile_option))
		settings.SetCurrentProfile(parser.value(profile_option));
	Settings alt_settings(parser.isSet(profile_option) ? "" : settings.GetCurrentProfile());
	if(!settings.GetCurrentProfile().isEmpty())
		QGuiApplication::setApplicationDisplayName(QStringLiteral("%1 \u00b7 %2").arg(AppDisplayName(), settings.GetCurrentProfile()));
	bool use_alt_settings = false;
	if(!parser.isSet(profile_option))
		use_alt_settings = true;

	if(parser.isSet(opengl_option))
	{
		Settings *active_settings = use_alt_settings ? &alt_settings : &settings;
		active_settings->SetRenderBackend(RenderBackend::OpenGL);
		active_settings->SetVulkanStartupPending(false);
		active_settings->SetVulkanStartupFailures(0);
		active_settings->Sync();
	}

	if(args.length() == 0)
		return RunMain(app, use_alt_settings ? &alt_settings : &settings, exit_app_on_stream_exit);

	if(args[0] == "list")
	{
		for(const auto &host : settings.GetRegisteredHosts())
			printf("Host: %s \n", host.GetServerNickname().toLocal8Bit().constData());
		return 0;
	}
	if(args[0] == "stream")
	{
		if(args.length() < 2)
			parser.showHelp(1);

		//QString host = args[sizeof(args) -1]; //the ip is always the last param for stream
		QString host = args[args.size()-1];
		QByteArray morning;
		QByteArray regist_key;
		QString initial_login_passcode;
		ChiakiTarget target = CHIAKI_TARGET_PS4_10;

		if(parser.value(regist_key_option).isEmpty() && parser.value(morning_option).isEmpty())
		{
			if(args.length() < 3)
				parser.showHelp(1);

			bool found = false;
			for(const auto &temphost : settings.GetRegisteredHosts())
			{
				if(temphost.GetServerNickname() == args[1])
				{
					found = true;
					morning = temphost.GetRPKey();
					regist_key = temphost.GetRPRegistKey();
					target = temphost.GetTarget();
					break;
				}
			}
			if(!found)
			{
				printf("No configuration found for '%s'\n", args[1].toLocal8Bit().constData());
				return 1;
			}
		}
		else
		{
			// TODO: explicit option for target
			regist_key = parser.value(regist_key_option).toUtf8();
			if(regist_key.length() > sizeof(ChiakiConnectInfo::regist_key))
			{
				printf("Given regist key is too long (expected size <=%llu, got %" PRIdQSIZETYPE")\n",
					(unsigned long long)sizeof(ChiakiConnectInfo::regist_key),
					regist_key.length());
				return 1;
			}
			regist_key += QByteArray(sizeof(ChiakiConnectInfo::regist_key) - regist_key.length(), 0);
			morning = QByteArray::fromBase64(parser.value(morning_option).toUtf8());
			if(morning.length() != sizeof(ChiakiConnectInfo::morning))
			{
				printf("Given morning has invalid size (expected %llu, got %" PRIdQSIZETYPE")\n",
					(unsigned long long)sizeof(ChiakiConnectInfo::morning),
					morning.length());
				printf("Given morning has invalid size (expected %llu)", (unsigned long long)sizeof(ChiakiConnectInfo::morning));
				return 1;
			}
		}
		if ((parser.isSet(stretch_option) && (parser.isSet(zoom_option) || parser.isSet(fullscreen_option))) || (parser.isSet(zoom_option) && parser.isSet(fullscreen_option)))
		{
			printf("Must choose between fullscreen, zoom or stretch option.");
			return 1;
		}
		if(parser.value(passcode_option).isEmpty())
		{
			//Set to empty if it wasn't given by user.
			initial_login_passcode = QString("");
		}
		else
		{
			initial_login_passcode = parser.value(passcode_option);
			if(initial_login_passcode.length() != 4)
			{
				printf("Login passcode must be 4 digits. You entered %" PRIdQSIZETYPE "digits)\n", initial_login_passcode.length());
				return 1;
			}
		}
		
		StreamSessionConnectInfo connect_info(
				use_alt_settings ? &alt_settings : &settings,
				target,
				std::move(host),
				QString(),
				std::move(regist_key),
				std::move(morning),
				std::move(initial_login_passcode),
				QString(),
				false,
				parser.isSet(fullscreen_option),
				parser.isSet(zoom_option),
				parser.isSet(stretch_option));

		return RunStream(app, connect_info);
	}
#ifdef CHIAKI_ENABLE_CLI
	else if(cli_commands.contains(args[0]))
	{
		ChiakiLog log;
		// TODO: add verbose arg
		chiaki_log_init(&log, CHIAKI_LOG_ALL & ~CHIAKI_LOG_VERBOSE, chiaki_log_cb_print, nullptr);

		const auto &cmd = cli_commands[args[0]];
		int sub_argc = args.count();
		QVector<QByteArray> sub_argv_b(sub_argc);
		QVector<char *> sub_argv(sub_argc);
		for(size_t i=0; i<sub_argc; i++)
		{
			sub_argv_b[i] = args[i].toLocal8Bit();
			sub_argv[i] = sub_argv_b[i].data();
		}
		return cmd.cmd(&log, sub_argc, sub_argv.data());
	}
#endif
	else
	{
		parser.showHelp(1);
	}
}

namespace {

// Tells the backend when the user switches from the controller to the physical keyboard or mouse,
// so the UI shows keyboard hints instead of controller glyphs (Chiaki.lastInputFromController).
// The controller side is reported by QmlController. Controller buttons arrive as synthesized key
// events (not spontaneous, no scan code), so they never count as keyboard input here.
// Never consumes an event.
class InputSourceFilter : public QObject
{
public:
	InputSourceFilter(QmlBackend *backend, QObject *parent)
		: QObject(parent)
		, backend(backend)
	{
		controller_mode = backend->lastInputFromController();
		since_controller.start();
		connect(backend, &QmlBackend::lastInputFromControllerChanged, this, [this]() {
			controller_mode = this->backend->lastInputFromController();
			if(controller_mode)
			{
				since_controller.restart();
				have_mouse_pos = false; // the next move only records where the pointer is
			}
		});
	}

protected:
	bool eventFilter(QObject *watched, QEvent *event) override
	{
		if(!controller_mode)
			return false;
		switch(event->type())
		{
			case QEvent::KeyPress: {
				auto *key = static_cast<QKeyEvent *>(event);
				if(key->spontaneous() || key->nativeScanCode() != 0)
					notePhysicalInput();
				break;
			}
			case QEvent::MouseMove: {
				if(!event->spontaneous())
					break;
				const QPointF pos = static_cast<QMouseEvent *>(event)->globalPosition();
				// Ignore sub-pixel jitter and the hover events Qt re-sends when the scene changes.
				if(have_mouse_pos && (pos - last_mouse_pos).manhattanLength() < 4.0)
					break;
				const bool first = !have_mouse_pos;
				have_mouse_pos = true;
				last_mouse_pos = pos;
				if(!first)
					notePhysicalInput();
				break;
			}
			case QEvent::MouseButtonPress:
			case QEvent::Wheel:
			case QEvent::TouchBegin:
				if(event->spontaneous())
					notePhysicalInput();
				break;
			default:
				break;
		}
		return false;
	}

private:
	void notePhysicalInput()
	{
		// Debounce: a stray mouse nudge right after a controller press does not flip the hints.
		if(since_controller.elapsed() < 500)
			return;
		backend->noteInputSource(false);
	}

	QmlBackend *backend = nullptr;
	bool controller_mode = false;
	bool have_mouse_pos = false;
	QPointF last_mouse_pos;
	QElapsedTimer since_controller;
};

void InstallInputSourceFilter(QGuiApplication &app, QmlMainWindow &window)
{
	if(QmlBackend *backend = window.getBackend())
		app.installEventFilter(new InputSourceFilter(backend, &window));
}

}

int RunMain(QGuiApplication &app, Settings *settings, bool exit_app_on_stream_exit)
{
	const bool update_trial = TakeUpdateTrial();
	QmlMainWindow main_window(settings, exit_app_on_stream_exit);
	InstallInputSourceFilter(app, main_window);
	main_window.show();
	WatchUpdateStart(&main_window, update_trial);
	return app.exec();
}

int RunStream(QGuiApplication &app, const StreamSessionConnectInfo &connect_info)
{
	// An update restarts the app without this command; reporting here too keeps it from being undone for no reason
	const bool update_trial = TakeUpdateTrial();
	QmlMainWindow main_window(connect_info);
	InstallInputSourceFilter(app, main_window);
	main_window.show();
	WatchUpdateStart(&main_window, update_trial);
	return app.exec();
}
