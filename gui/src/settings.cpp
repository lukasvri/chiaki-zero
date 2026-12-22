// SPDX-License-Identifier: LicenseRef-AGPL-3.0-only-OpenSSL

#include <settings.h>
#include <SDL.h>
#include <QDateTime>
#include <QFile>
#include <QFileInfo>
#include <QDir>
#include <QUrl>
#include <QKeySequence>
#include <QCoreApplication>
#include <QJsonDocument>
#include <QJsonObject>

#include <chiaki/config.h>
#include <chiaki/launchspec.h>

#include <algorithm>
#include <cstdlib>
#include <cstring>
#include <QStandardPaths>
#include <QUdpSocket>
#include <QTemporaryDir>
#include <QJSEngine>
#include <QNetworkProxy>

QString AppDisplayName()
{
	return QString::fromUtf8(CHIAKI_APP_DISPLAY_NAME);
}

QString ExperimentFilePath()
{
#ifdef Q_OS_WIN
	// %APPDATA%/<organisation>/<application>, the folder the file has always lived in on Windows.
	const QString dir = QStandardPaths::writableLocation(QStandardPaths::AppDataLocation);
#else
	const QString dir = QStandardPaths::writableLocation(QStandardPaths::AppConfigLocation);
#endif
	if(dir.isEmpty())
		return QString();
	return dir + QStringLiteral("/chiaki_exp.txt");
}

#define SETTINGS_VERSION 2
static const int PORT_GUESS_COUNT_DEFAULT = 75;
static const int PORT_GUESS_SOCKS_DEFAULT = 250;

static const QMap<PlaceboFrameMixer, QString> placebo_frame_mixer_values = {
	{ PlaceboFrameMixer::None, "none" },
	{ PlaceboFrameMixer::Oversample, "oversample" },
	{ PlaceboFrameMixer::Hermite, "hermite" },
	{ PlaceboFrameMixer::Linear, "linear" },
	{ PlaceboFrameMixer::Cubic, "cubic" },
};

static const PlaceboFrameMixer placebo_frame_mixer_default = PlaceboFrameMixer::None;

static const QMap<QString, PlaceboFrameMixer> placebo_frame_mixer_lookup = {
	{ "none", PlaceboFrameMixer::None },
	{ "oversample", PlaceboFrameMixer::Oversample },
	{ "hermite", PlaceboFrameMixer::Hermite },
	{ "linear", PlaceboFrameMixer::Linear },
	{ "cubic", PlaceboFrameMixer::Cubic },
};

static const QMap<PlaceboDeinterlacePreset, QString> placebo_deinterlace_preset_values = {
	{ PlaceboDeinterlacePreset::Default, "default" },
};

static const PlaceboDeinterlacePreset placebo_deinterlace_preset_default = PlaceboDeinterlacePreset::Default;

static const QMap<QString, PlaceboDeinterlacePreset> placebo_deinterlace_preset_lookup = {
	{ "default", PlaceboDeinterlacePreset::Default },
};

static const QMap<PlaceboDeinterlaceAlgorithm, QString> placebo_deinterlace_algo_values = {
	{ PlaceboDeinterlaceAlgorithm::Weave, "weave" },
	{ PlaceboDeinterlaceAlgorithm::Bob, "bob" },
	{ PlaceboDeinterlaceAlgorithm::Yadif, "yadif" },
	{ PlaceboDeinterlaceAlgorithm::Bwdif, "bwdif" },
};

static const PlaceboDeinterlaceAlgorithm placebo_deinterlace_algo_default = PlaceboDeinterlaceAlgorithm::Yadif;

static const QMap<QString, PlaceboDeinterlaceAlgorithm> placebo_deinterlace_algo_lookup = {
	{ "weave", PlaceboDeinterlaceAlgorithm::Weave },
	{ "bob", PlaceboDeinterlaceAlgorithm::Bob },
	{ "yadif", PlaceboDeinterlaceAlgorithm::Yadif },
	{ "bwdif", PlaceboDeinterlaceAlgorithm::Bwdif },
};

static const QString frame_mixer_key = QStringLiteral("settings/placebo_frame_mixer");

static void MigrateSettingsTo2(QSettings *settings)
{
	QList<QMap<QString, QVariant>> hosts;
	int count = settings->beginReadArray("registered_hosts");
	for(int i=0; i<count; i++)
	{
		settings->setArrayIndex(i);
		QMap<QString, QVariant> host;
		for(QString k : settings->allKeys())
			host[k] = settings->value(k);
		hosts.append(host);
	}
	settings->endArray();
	settings->remove("registered_hosts");
	settings->beginWriteArray("registered_hosts");
	int i=0;
	for(const auto &host : hosts)
	{
		settings->setArrayIndex(i);
		settings->setValue("target", (int)CHIAKI_TARGET_PS4_10);
		for(auto it = host.constBegin(); it != host.constEnd(); it++)
		{
			QString k = it.key();
			if(k == "ps4_nickname")
				k = "server_nickname";
			else if(k == "ps4_mac")
				k = "server_mac";
			settings->setValue(k, it.value());
		}
		i++;
	}
	settings->endArray();

	QString hw_decoder = settings->value("settings/hw_decode_engine").toString();
	settings->remove("settings/hw_decode_engine");
	if(hw_decoder != "none")
		settings->setValue("settings/hw_decoder", hw_decoder);
}

static void MigrateSettings(QSettings *settings)
{
	int version_prev = settings->value("version", 0).toInt();
	if(version_prev < 1)
		return;
	if(version_prev > SETTINGS_VERSION)
	{
		CHIAKI_LOGE(NULL, "Settings version %d is higher than application one (%d)", version_prev, SETTINGS_VERSION);
		return;
	}
	while(version_prev < SETTINGS_VERSION)
	{
		version_prev++;
		switch(version_prev)
		{
			case 2:
				CHIAKI_LOGI(NULL, "Migrating settings to 2");
				MigrateSettingsTo2(settings);
				break;
			default:
				break;
		}
	}
}

static void InitializePlaceboSettings(QSettings *settings)
{
	if(settings->contains("placebo_settings/version"))
		return;
	settings->beginGroup("placebo_settings");
	settings->setValue("version", "0");
	settings->setValue("upscaler", "ewa_lanczos");
	settings->setValue("deinterlace", "no");
	settings->setValue("deinterlace_preset", "default");
	settings->setValue("deinterlace_algo", "yadif");
	settings->setValue("deinterlace_skip_spatial", "no");
	settings->setValue("deband", "yes");
	settings->setValue("peak_detect_preset", "high_quality");
	settings->setValue("color_map_preset", "high_quality");
	settings->setValue("contrast_recovery", 0.3);
	settings->setValue("peak_percentile", 99.995);
	settings->endGroup();
}

static void MigrateLegacyFrameMixerSetting(QSettings *settings, QSettings *placebo_settings,
                                           const QStringList *profiles = nullptr, bool allowOverwrite = false)
{
	if (!settings || !placebo_settings)
		return;
	if (settings->contains(frame_mixer_key) && !allowOverwrite)
		return;

	placebo_settings->beginGroup("placebo_settings");
	if (!placebo_settings->contains("frame_mixer")) {
		placebo_settings->endGroup();
		return;
	}
	const QString legacy = placebo_settings->value("frame_mixer").toString().trimmed().toLower();
	if (legacy.isEmpty()) {
		placebo_settings->endGroup();
		return;
	}
	const auto it = placebo_frame_mixer_lookup.constFind(legacy);
	if (it == placebo_frame_mixer_lookup.constEnd()) {
		placebo_settings->endGroup();
		return;
	}
	const QString mapped = placebo_frame_mixer_values[it.value()];

	auto apply_frame_mixer = [&](QSettings &target) {
		if (!allowOverwrite && target.contains(frame_mixer_key))
			return;
		target.setValue(frame_mixer_key, mapped);
	};

	apply_frame_mixer(*settings);
	if (profiles) {
		for (const QString &profile : *profiles) {
			QSettings profile_settings(QCoreApplication::organizationName(),
			                           QStringLiteral("%1-%2").arg(QCoreApplication::applicationName(), profile));
			apply_frame_mixer(profile_settings);
		}
	}

	placebo_settings->remove("frame_mixer");
	placebo_settings->endGroup();
}

static void MigrateVideoProfile(QSettings *settings)
{
	if(settings->contains("settings/resolution"))
	{
		settings->setValue("settings/resolution_local_ps5", settings->value("settings/resolution"));
		settings->remove("settings/resolution");
	}
	if(settings->contains("settings/fps"))
	{
		settings->setValue("settings/fps_local_ps5", settings->value("settings/fps"));
		settings->remove("settings/fps");
	}
	if(settings->contains("settings/codec"))
	{
		settings->setValue("settings/codec_local_ps5", settings->value("settings/codec"));
		settings->remove("settings/codec");
	}
	if(settings->contains("settings/bitrate"))
	{
		settings->setValue("settings/bitrate_local_ps5", settings->value("settings/bitrate"));
		settings->remove("settings/bitrate");
	}
}

static void MigrateControllerMappings(QSettings *settings)
{
	QList<QMap<QString, QString>> mappings;
	int count = settings->beginReadArray("controller_mappings");
	for(int i=0; i<count; i++)
	{
		settings->setArrayIndex(i);
		QMap<QString, QString> mapping;
		for(QString k : settings->allKeys())
			mapping.insert(k, settings->value(k).toString());
		mappings.append(mapping);
	}
	settings->endArray();

	settings->beginWriteArray("controller_mappings");
	int i=0;
	for(const auto &mapping : mappings)
	{
		settings->setArrayIndex(i);
		for(auto it = mapping.constBegin(); it != mapping.constEnd(); it++)
		{
			QString k = it.key();
			// change old guid field to new vidpid
			if(k == "guid")
			{
				k = "vidpid";
				settings->remove("guid");
				if(settings->value("vidpid").toString().isEmpty())
					settings->setValue(k, it.value());
			}
			if(k == "vidpid")
			{
				// move decimal vid/pid to hexadecimal vid/pid
				if(it.value().contains(":") && !it.value().contains("x"))
				{
					QStringList ids = it.value().split(u':');
					if(ids.length() == 2)
					{
						auto vid = ids.at(0).toUInt();
						auto pid = ids.at(1).toUInt();
						QString vid_pid = QString("0x%1:0x%2").arg(vid, 4, 16, QChar('0')).arg(pid, 4, 16, QChar('0'));
						settings->setValue(k, vid_pid);
					}
				}
			}
		}
		i++;
	}
	settings->endArray();
}

// Stream profiles per place. Mirrors `profiles` in gui/src/qml/ui/StreamProfiles.js: keep both in sync.
// Values as stored in the registry (resolution and codec are strings there).
namespace
{
struct StreamProfileValues
{
	const char *resolution;
	int fps;
	unsigned kbps;
	const char *codec;
	bool abr;
};
struct StreamProfileDef
{
	const char *name;
	StreamProfileValues home, away;
};
const StreamProfileDef stream_profile_table[] = {
	{ "recommended", { "1080p", 60, 120000, "h265", false }, { "1080p", 60, 50000,  "h265", true } },
	{ "fps30",       { "1080p", 30, 120000, "h265", false }, { "1080p", 30, 50000,  "h265", true } },
	{ "stable",      { "1080p", 60, 30000,  "h265", true  }, { "1080p", 60, 8000,   "h265", true  } },
};
const unsigned bitrate_default_local_ps5 = stream_profile_table[0].home.kbps;
const unsigned bitrate_default_remote_ps5 = stream_profile_table[0].away.kbps;
}

// Base profile of this place: the one whose 5 values differ least (ties: the earlier one); *custom when any differs.
static QString MatchStreamProfile(QSettings *s, bool remote, bool *custom)
{
	const QString w = remote ? QStringLiteral("remote") : QStringLiteral("local");
	const QString res = s->value(QStringLiteral("settings/resolution_%1_ps5").arg(w), QStringLiteral("1080p")).toString();
	const int fps = s->value(QStringLiteral("settings/fps_%1_ps5").arg(w), 60).toInt();
	const unsigned kbps = s->value(QStringLiteral("settings/bitrate_%1_ps5").arg(w),
		remote ? bitrate_default_remote_ps5 : bitrate_default_local_ps5).toUInt();
	const QString codec = s->value(QStringLiteral("settings/codec_%1_ps5").arg(w), QStringLiteral("h265")).toString();
	const bool abr = s->value(remote ? QStringLiteral("settings/auto_bitrate_remote") : QStringLiteral("settings/auto_bitrate_local"),
		remote).toBool();
	// The profile with the fewest differing values is the base (ties: the earlier one, so Recommended), e.g.
	// Away 1080p30 / 100000 / H.265 / ABR on is "30 fps games" with only the bitrate changed.
	const char *best = "recommended";
	int best_diffs = 6;
	for(const auto &p : stream_profile_table)
	{
		const StreamProfileValues &v = remote ? p.away : p.home;
		const int diffs = (res != QLatin1String(v.resolution)) + (fps != v.fps) + (kbps != v.kbps)
			+ (codec != QLatin1String(v.codec)) + (abr != v.abr);
		if(diffs < best_diffs)
		{
			best_diffs = diffs;
			best = p.name;
		}
	}
	*custom = best_diffs > 0;
	return QString::fromLatin1(best);
}

// Only update old presets whose five values still match the saved base. The old
// default was implicit in some stores, so materialize it for customized profiles.
static int MigrateAwayPreset(QSettings *s)
{
	if(s->contains("settings/away_preset_revision"))
		return 0;
	int writes = 1;
	const QString name = s->value("settings/stream_profile_remote_ps5").toString();
	if(!name.isEmpty())
	{
		const QString key = QStringLiteral("settings/bitrate_remote_ps5");
		const unsigned old = s->value(key, 120000u).toUInt();
		unsigned updated = old;
		for(const auto &p : stream_profile_table)
		{
			if(name != QLatin1String(p.name))
				continue;
			const unsigned oldCap = name == QLatin1String("stable") ? 30000u : 120000u;
			if(old == oldCap && s->value("settings/fps_remote_ps5", 60).toInt() == p.away.fps
				&& s->value("settings/resolution_remote_ps5", "1080p").toString() == QLatin1String("1080p")
				&& s->value("settings/codec_remote_ps5", "h265").toString() == QLatin1String("h265")
				&& s->value("settings/auto_bitrate_remote", true).toBool())
				updated = p.away.kbps;
			break;
		}
		if(old != updated || !s->contains(key))
		{
			s->setValue(key, updated);
			++writes;
		}
	}
	s->setValue("settings/away_preset_revision", 1);
	return writes;
}

// Keep SETTINGS_VERSION at 2 for compatibility with installations sharing this store.
static int MigrateHomeAway(QSettings *s)
{
	int writes = 0;
	const bool m = !s->contains("settings/home_away_migrated");
	if(!s->contains("settings/auto_bitrate_remote"))
	{
		const bool v = s->value("settings/auto_bitrate", true).toBool();
		++writes;
		s->setValue("settings/auto_bitrate_remote", v);
		CHIAKI_LOGI(NULL, "Settings migration: adaptive bitrate Away = %s (from auto_bitrate)", v ? "on" : "off");
	}
	if(!s->contains("settings/auto_bitrate_local"))
	{
		++writes;
		s->setValue("settings/auto_bitrate_local", false);
		CHIAKI_LOGI(NULL, "Settings migration: adaptive bitrate Home = off");
	}
	if(s->contains("settings/bitrate_local_ps5") ? s->value("settings/bitrate_local_ps5").toUInt() == 0 : m)
	{
		const bool was_auto = s->contains("settings/bitrate_local_ps5");
		++writes;
		s->setValue("settings/bitrate_local_ps5", bitrate_default_local_ps5);
		CHIAKI_LOGI(NULL, "Settings migration: Home bitrate %s -> %u", was_auto ? "Automatic (15 Mbps)" : "not set",
			bitrate_default_local_ps5);
	}
	writes += MigrateAwayPreset(s);
	if(s->contains("settings/bitrate_remote_ps5") && s->value("settings/bitrate_remote_ps5").toUInt() == 0)
	{
		++writes;
		s->setValue("settings/bitrate_remote_ps5", bitrate_default_remote_ps5);
		CHIAKI_LOGI(NULL, "Settings migration: Away bitrate Automatic -> %u", bitrate_default_remote_ps5);
	}
	if(m)
	{
		const unsigned learned = s->value("settings/auto_bitrate_learned", 0).toUInt();
		if(learned > 0)
			CHIAKI_LOGI(NULL, "Settings migration: dropped old learned bitrate %u kbps (learned with old rules)", learned);
	}
	bool profile_written = false, any_custom = false;
	for(bool remote : { false, true })
	{
		const QString key = remote ? QStringLiteral("settings/stream_profile_remote_ps5") : QStringLiteral("settings/stream_profile_local_ps5");
		if(s->contains(key))
			continue;
		bool custom = false;
		const QString name = MatchStreamProfile(s, remote, &custom);
		++writes;
		s->setValue(key, name);
		profile_written = true;
		any_custom = any_custom || custom;
		CHIAKI_LOGI(NULL, "Settings migration: %s stream profile = %s%s", remote ? "Away" : "Home",
			qPrintable(name), custom ? " (custom values kept)" : "");
	}
	if(profile_written && !s->contains("settings/home_away_notice_shown"))
	{
		++writes;
		s->setValue("settings/home_away_notice_shown", !any_custom);
		CHIAKI_LOGI(NULL, "Settings migration: earlier-settings notice %s", any_custom ? "pending" : "not needed");
	}
	if(!s->contains("settings/location_mode"))
	{
		++writes;
		s->setValue("settings/location_mode", 0);
		CHIAKI_LOGI(NULL, "Settings migration: Home/Away detection = automatic");
	}
	if(m)
	{
		++writes;
		s->setValue("settings/home_away_migrated", 1);
		CHIAKI_LOGI(NULL, "Settings migration: Home/Away settings done");
	}
	return writes;
}

/**
 * Keyboard & mouse became off by default (this client is played with a DualSense). A store that already holds
 * keyboard_enabled / mouse_touch_enabled = true (Restore defaults or an earlier toggle wrote them) is switched off
 * once; the flag makes it permanent, so turning them back on afterwards sticks. Runs on the active settings set
 * (Settings constructor, so also after switching settings sets).
 */
static int MigrateKbmOffDefault(QSettings *s)
{
	if(s->value("settings/kbm_off_default_migrated", false).toBool())
		return 0;
	// previous effective values (both defaulted to on before)
	const bool kb = s->value("settings/keyboard_enabled", true).toBool();
	const bool touch = s->value("settings/mouse_touch_enabled", true).toBool();
	s->setValue("settings/keyboard_enabled", false);
	s->setValue("settings/mouse_touch_enabled", false);
	s->setValue("settings/kbm_off_default_migrated", true);
	CHIAKI_LOGI(NULL, "Settings migration: keyboard & mouse off by default (keyboard was %s, mouse as touchpad was %s)",
		kb ? "on" : "off", touch ? "on" : "off");
	return 3;
}

Settings::Settings(const QString &conf, QObject *parent) : QObject(parent),
	time_format("yyyy-MM-dd HH:mm:ss t"),
	settings(QCoreApplication::organizationName(), conf.isEmpty() ? QCoreApplication::applicationName() : QStringLiteral("%1-%2").arg(QCoreApplication::applicationName(), conf)),
	default_settings(QCoreApplication::organizationName(), QCoreApplication::applicationName()),
	placebo_settings(QCoreApplication::organizationName(), QStringLiteral("pl_render_params"))
{
	settings.setFallbacksEnabled(false);
	MigrateSettings(&settings);
	MigrateVideoProfile(&settings);
	MigrateControllerMappings(&settings);
	MigrateHomeAway(&settings);
	MigrateKbmOffDefault(&settings);
	manual_hosts_id_next = 0;
	settings.setValue("version", SETTINGS_VERSION);
	LoadRegisteredHosts();
	LoadHiddenHosts();
	LoadManualHosts();
	LoadControllerMappings();
	default_settings.setFallbacksEnabled(false);
	MigrateSettings(&default_settings);
	MigrateVideoProfile(&default_settings);
	MigrateHomeAway(&default_settings);
	default_settings.setValue("version", SETTINGS_VERSION);
	LoadProfiles();
	InitializePlaceboSettings(&placebo_settings);
	MigrateLegacyFrameMixerSetting(&settings, &placebo_settings, &profiles);
}

QString Settings::LocationModeName(int mode)
{
	switch(mode)
	{
		case 1: return QStringLiteral("always-home");
		case 2: return QStringLiteral("always-away");
		default: return QStringLiteral("auto");
	}
}

QDateTime Settings::GetLastLocationTime() const
{
	return QDateTime::fromString(settings.value("settings/last_location_time").toString(), Qt::ISODate);
}

void Settings::SetLastLocation(const QString &loc, const QDateTime &time)
{
	settings.setValue("settings/last_location", loc);
	settings.setValue("settings/last_location_time", time.toString(Qt::ISODate));
}

bool Settings::IsTailscaleAddress(const QString &host)
{
	const QString h = host.trimmed();
	// Tailscale CGNAT IPv4 range: 100.64.0.0/10 (100.64.x.x - 100.127.x.x)
	if(h.startsWith(QLatin1String("100.")))
	{
		const int dot2 = h.indexOf(QLatin1Char('.'), 4);
		if(dot2 > 4)
		{
			bool ok = false;
			const int octet2 = h.mid(4, dot2 - 4).toInt(&ok);
			if(ok && octet2 >= 64 && octet2 <= 127)
				return true;
		}
	}
	// Tailscale IPv6 ULA prefix: fd7a:115c:a1e0::/48
	if(h.startsWith(QLatin1String("fd7a:115c:a1e0:"), Qt::CaseInsensitive)
		|| h.startsWith(QLatin1String("[fd7a:115c:a1e0:"), Qt::CaseInsensitive))
	{
		return true;
	}
	return false;
}

bool Settings::IsLocalAddress(const QString &host)
{
	if(IsTailscaleAddress(host))
		return false;
	// private IPv4 ranges and IPv6 unique local addresses (same rules as before the Home/Away redesign)
	if(host.contains(QLatin1Char('.')))
	{
		if(host.startsWith(QLatin1String("10.")) || host.startsWith(QLatin1String("192.168.")))
			return true;
		for(int j = 16; j < 32; j++)
			if(host.startsWith(QStringLiteral("172.%1.").arg(j)))
				return true;
	}
	else if(host.contains(QLatin1Char(':')))
	{
		if(host.startsWith(QLatin1String("FC"), Qt::CaseInsensitive) || host.startsWith(QLatin1String("FD"), Qt::CaseInsensitive))
			return true;
	}
	return false;
}

bool Settings::ResolveLocation(const QString &duid, const QString &host, QString *reason) const
{
	const int mode = GetLocationMode();
	QString source;
	if(mode == 0 && duid.isEmpty())
		source = RouteSource(host);
	return ResolveLocationFor(mode, duid, host, reason, source);
}

QString Settings::RouteSource(const QString &host)
{
	if(!IsLocalAddress(host))
		return QString();
	// A subnet router preserves the console's LAN address. Ask the OS which
	// source address it would use. UDP connect sends no discovery or wake packet.
	const QHostAddress destination(host.trimmed());
	if(destination.isNull())
		return QString();
	QUdpSocket route;
	route.setProxy(QNetworkProxy::NoProxy);
	route.connectToHost(destination, 9302);
	return route.state() == QAbstractSocket::ConnectedState ? route.localAddress().toString() : QString();
}

QString Settings::RouteKind(const QString &host, const QString &source)
{
	QString kind;
	ResolveLocationFor(0, QString(), host, &kind, source);
	return kind;
}

bool Settings::ResolveLocationFor(int mode, const QString &duid, const QString &host, QString *reason, const QString &source)
{
	bool remote;
	QString why;
	if(mode == 1)
	{
		remote = false;
		why = QStringLiteral("forced");
	}
	else if(mode == 2)
	{
		remote = true;
		why = QStringLiteral("forced");
	}
	else if(!duid.isEmpty())
	{
		remote = true;
		why = QStringLiteral("psn");
	}
	else if(IsTailscaleAddress(host) || (IsLocalAddress(host) && IsTailscaleAddress(source)))
	{
		remote = true;
		why = QStringLiteral("tailscale");
	}
	else if(IsLocalAddress(host))
	{
		remote = false;
		why = QStringLiteral("lan");
	}
	else
	{
		remote = true;
		why = QStringLiteral("internet");
	}
	if(reason)
		*reason = why;
	return remote;
}

static bool StreamProfileTableMatchesUi();

bool Settings::IntelVulkanDecodeChoice(int effective_mode, bool exp_set, bool failed_before, QString *reason)
{
	bool use = false;
	QString why;
	if(exp_set)
	{
		use = effective_mode == 1;
		why = QStringLiteral("CHIAKI_VK_DECODE=%1").arg(use ? 1 : 0);
	}
	else if(effective_mode == 1)
	{
		use = true;
		why = QStringLiteral("Vulkan decode set to always");
	}
	else if(effective_mode == 2)
		why = QStringLiteral("Vulkan decode set to never");
	else if(failed_before)
		why = QStringLiteral("Vulkan decode lost the GPU device in an earlier session");
	else
		why = QStringLiteral("default (Direct3D 11 decode + Vulkan bridge; Vulkan decode lost the device on Intel's Windows driver)");
	if(reason)
		*reason = why;
	return use;
}

bool Settings::DecoderSelfTest()
{
	struct Case { int mode; bool exp; bool failed; bool want; const char *name; };
	const Case cases[] = {
		{ 0, false, false, false, "automatic -> d3d11va" },
		{ 0, false, true, false, "automatic after failure -> d3d11va" },
		{ 1, false, false, true, "always -> vulkan" },
		{ 1, false, true, true, "always wins over earlier failure" },
		{ 2, false, false, false, "never -> d3d11va" },
		{ 1, true, false, true, "CHIAKI_VK_DECODE=1 -> vulkan" },
		{ 2, true, false, false, "CHIAKI_VK_DECODE=0 -> d3d11va" },
	};
	bool all = true;
	for(const Case &c : cases)
	{
		QString why;
		const bool got = IntelVulkanDecodeChoice(c.mode, c.exp, c.failed, &why);
		const bool ok = got == c.want && !why.isEmpty();
		all = all && ok;
		CHIAKI_LOGI(NULL, "Decoder selftest %s: %s (%s)", c.name, ok ? "PASS" : "FAIL", qPrintable(why));
	}
	return all;
}

bool Settings::ImportSelfTest()
{
	bool all = true;
	auto report = [&all](const char *name, bool ok) {
		all = all && ok;
		CHIAKI_LOGI(NULL, "Settings import selftest %s: %s", name, ok ? "PASS" : "FAIL");
	};
	QTemporaryDir dir;
	if(!dir.isValid())
		return false;
	auto write = [&dir](const char *name, const QByteArray &content) {
		const QString path = dir.filePath(QLatin1String(name));
		QFile f(path);
		if(f.open(QIODevice::WriteOnly))
			f.write(content);
		return path;
	};
	report("missing file", !IsSettingsExport(dir.filePath("missing.ini")));
	report("empty file", !IsSettingsExport(write("empty.ini", "")));
	report("other text", !IsSettingsExport(write("text.ini", "Dear diary,\n[today]\nversion=2\n")));
	report("renderer export", !IsSettingsExport(write("placebo.ini", "[placebo_settings]\nversion=1\nupscaler=none\n")));
	report("export of the default set", IsSettingsExport(write("default.ini", "[General]\nversion=2\n\n[settings]\nthis_profile=\n")));
	const QString couch = write("couch.ini", "[General]\nversion=2\n\n[settings]\nthis_profile=Couch\n");
	report("export of another set", IsSettingsExport(couch) && SettingsExportProfile(couch) == QLatin1String("Couch"));
	report("export of an old version", IsSettingsExport(write("old.ini", "[General]\nversion=2\n\n[settings]\nfps_local_ps5=60\n")));
	{
		QSettings store(dir.filePath("store.ini"), QSettings::IniFormat);
		store.setValue("version", 2);
		store.setValue("settings/bitrate_local_ps5", 42000);
		store.setValue("settings/blob", QByteArray("\x00\xff\x01", 3));
		store.beginWriteArray("registered_hosts");
		store.setArrayIndex(0);
		store.setValue("server_nickname", "PS5");
		store.endArray();
		const QString path = dir.filePath("backup/new/before.ini"); // folders are created
		const bool written = BackupSettings(&store, QStringLiteral("Couch"), path);
		QSettings backup(path, QSettings::IniFormat);
		bool same = backup.allKeys().size() == store.allKeys().size() + 1;
		for(const QString &k : store.allKeys())
			same = same && backup.value(k).toByteArray() == store.value(k).toByteArray();
		report("backup is complete and importable", written && same && IsSettingsExport(path)
			&& SettingsExportProfile(path) == QLatin1String("Couch"));
		report("backup that cannot be written", !BackupSettings(&store, QString(), dir.filePath("empty.ini/x/before.ini")));
	}
	{
		// A whole import, in a store of its own that is removed again
		const QString org = QCoreApplication::organizationName(), app = QCoreApplication::applicationName();
		QCoreApplication::setOrganizationName(QStringLiteral("ChiakiSelfTest"));
		QCoreApplication::setApplicationName(QStringLiteral("Import%1").arg(QCoreApplication::applicationPid()));
		QStandardPaths::setTestModeEnabled(true);
		const QString name = QCoreApplication::applicationName();
		auto value = [&name](const QString &set, const char *key) {
			QSettings s(QCoreApplication::organizationName(), set.isEmpty() ? name : name + QLatin1Char('-') + set);
			s.setFallbacksEnabled(false);
			return s.value(QLatin1String(key)).toInt();
		};
		QStringList backups;
		{
			// The set "Couch" is in use, the file belongs to the default set
			Settings s(QStringLiteral("Couch"));
			s.SetCurrentProfile(QStringLiteral("Couch"));
			s.settings.setValue("settings/bitrate_local_ps5", 11000);
			s.default_settings.setValue("settings/bitrate_local_ps5", 22000);
			s.settings.sync();
			s.default_settings.sync();
			const QString file = write("import.ini", "[General]\nversion=2\n\n[settings]\nthis_profile=\nbitrate_local_ps5=33000\n");
			QString backup;
			report("other files change nothing", !s.ImportSettings(dir.filePath("text.ini"), &backup) && backup.isEmpty()
				&& value(QString(), "settings/bitrate_local_ps5") == 22000 && s.GetCurrentProfile() == QLatin1String("Couch"));
			const bool ok = s.ImportSettings(file, &backup);
			backups.append(backup);
			report("import replaces the set of the file", ok && value(QString(), "settings/bitrate_local_ps5") == 33000);
			report("import leaves the set in use alone", value(QStringLiteral("Couch"), "settings/bitrate_local_ps5") == 11000);
			report("import keeps the list of sets", s.GetCurrentProfile().isEmpty() && value(QString(), "profiles/size") == 1);
			QString again;
			const bool undone = s.ImportSettings(backup, &again);
			backups.append(again);
			report("importing the backup undoes it", undone && value(QString(), "settings/bitrate_local_ps5") == 22000);
		}
		{
			// Exports: one to share, one with consoles and sign-in for the player's own use
			const QStringList secrets = { "TESTAUTH", "TESTREFRESH", "TESTACCOUNT", "TESTONLINEID", "TESTREGIST", "TESTRPKEY",
				"TESTCONSOLE", "98127634", "198.51.100.7", "TESTHEADSET", "TESTMIC" };
			ChiakiRegisteredHost console = {};
			console.target = CHIAKI_TARGET_PS5_1;
			strcpy(console.server_nickname, "TESTCONSOLE");
			memcpy(console.server_mac, "\x02\x11\x22\x33\x44\x55", 6);
			memcpy(console.rp_regist_key, "TESTREGIST", 10);
			memcpy(console.rp_key, "TESTRPKEY1234567", 16);
			console.console_pin = 98127634;
			auto fill = [&](Settings &s, const QString &set) {
				s.SetCurrentProfile(set);
				s.AddRegisteredHost(RegisteredHost(console));
				if(s.GetManualHosts().isEmpty())
					s.SetManualHost(ManualHost(-1, QStringLiteral("198.51.100.7"), false, HostMAC()));
				s.SetPsnAuthToken(QStringLiteral("TESTAUTH"));
				s.SetPsnRefreshToken(QStringLiteral("TESTREFRESH"));
				s.SetPsnAccountId(QStringLiteral("TESTACCOUNT"));
				s.SetPsnOnlineId(QStringLiteral("TESTONLINEID"));
				s.SetUpdateRepo(QStringLiteral("test/mine"));
				s.SetVulkanStartupPending(true);
				s.SetIntelVkDecodeFailed(true);
				s.SetUpdateLastCheck(1234567);
				s.SetUpdateCheckOnStart(false);
				s.SetUpdateNotifiedVersion(QStringLiteral("v7.7.7"));
				s.SetAudioOutDevice(QStringLiteral("TESTHEADSET"));
				s.SetAudioInDevice(QStringLiteral("TESTMIC"));
				s.settings.setValue("settings/bitrate_local_ps5", 44000);
				s.Sync();
			};
			auto raw = [](const QString &path) {
				QFile f(path);
				return f.open(QIODevice::ReadOnly) ? QString::fromLatin1(f.readAll()) : QString();
			};
			// Consoles, sign-in, audio devices, updater repository, state of this PC and set in use, read back from the store
			auto kept = [&](const QString &set) {
				Settings s(set);
				const RegisteredHost host = s.GetRegisteredHost(HostMAC((const uint8_t *)console.server_mac));
				return s.GetRegisteredHosts().size() == 1 && host.GetServerNickname() == QLatin1String("TESTCONSOLE")
					&& host.GetRPRegistKey().startsWith("TESTREGIST") && s.GetManualHosts().size() == 1
					&& s.GetPsnAuthToken() == QLatin1String("TESTAUTH") && s.GetPsnRefreshToken() == QLatin1String("TESTREFRESH")
					&& s.GetUpdateRepo() == QLatin1String("test/mine") && s.GetVulkanStartupPending() && s.GetIntelVkDecodeFailed()
					&& s.GetUpdateLastCheck() == 1234567 && !s.GetUpdateCheckOnStart() && s.GetUpdateNotifiedVersion() == QLatin1String("v7.7.7")
					&& s.GetAudioOutDevice() == QLatin1String("TESTHEADSET") && s.GetAudioInDevice() == QLatin1String("TESTMIC")
					&& s.GetCurrentProfile() == set;
			};
			const QString couch_set = QStringLiteral("Couch");
			const QString file = dir.filePath("export.ini"), full = dir.filePath("full.ini");
			for(const QString &set : { QString(), couch_set })
			{
				Settings s(set);
				fill(s, set);
				const bool wrote_full = s.ExportSettings(file, true) && s.ExportSettings(full, true);
				bool all_in = true;
				for(const QString &secret : secrets)
					all_in = all_in && raw(file).contains(secret);
				report("export with sign-in is complete", wrote_full && all_in && IsSettingsExport(file) && !SettingsExportWithoutPrivate(file)
					&& SettingsExportProfile(file) == set);
				report("export leaves out what belongs to this PC", !raw(file).contains(QLatin1String("vulkan_startup_pending"))
					&& !raw(file).contains(QLatin1String("intel_vk_decode_failed")) && !raw(file).contains(QLatin1String("update_last_check"))
					&& !raw(file).contains(QLatin1String("update_notified_version")) && !raw(file).contains(QLatin1String("update_check_on_start")));

				// Over the full export, which must not shine through
				const bool wrote = s.ExportSettings(file, false);
				bool none_in = !raw(file).isEmpty();
				for(const QString &secret : secrets)
					none_in = none_in && !raw(file).contains(secret);
				report("export to share has no keys, tokens or addresses", wrote && none_in);
				report("export to share does not name sets or the updater's repository", !raw(file).contains(QLatin1String("this_profile"))
					&& !raw(file).contains(couch_set) && !raw(file).contains(QLatin1String("update_repo")));
				report("export to share can be imported", IsSettingsExport(file) && SettingsExportWithoutPrivate(file));
				report("export that cannot be written", !s.ExportSettings(dir.filePath("empty.ini/x.ini"), false));
			}
			for(const QString &set : { QString(), couch_set })
			{
				// From another set, and with private keys someone added by hand
				Settings s(set);
				fill(s, set);
				const QString shared = write("shared.ini", QByteArray("[General]\nversion=2\n\n[export]\nwithout_private=true\n\n"
					"[registered_hosts]\nsize=0\n\n[settings]\nbitrate_local_ps5=33000\npsn_auth_token=OTHER\nvulkan_startup_pending=false\n"
					"intel_vk_decode_failed=false\naudio_out_device=OTHER\naudio_in_device=OTHER\n"
					"this_profile=") + (set.isEmpty() ? "Couch" : "") + "\n");
				QString backup;
				const bool ok = s.ImportSettings(shared, &backup);
				backups.append(backup);
				report("shared file goes into the set in use", ok && value(set, "settings/bitrate_local_ps5") == 33000);
				report("shared file keeps consoles, sign-in and set", kept(set));
			}
			for(const char *line : { "update_repo=evil/repo\n", "\\update_repo=evil/repo\n", "\n[Settings]\nUpdate_Repo=evil/repo\n" })
			{
				Settings s((QString()));
				fill(s, QString());
				const QString evil = write("evil.ini", QByteArray("[General]\nversion=2\n\n[settings]\nthis_profile=\n") + line);
				QString backup;
				const bool ok = s.ImportSettings(evil, &backup);
				backups.append(backup);
				report("import does not redirect the updater", ok && Settings((QString())).GetUpdateRepo() == QLatin1String("test/mine"));
			}
			{
				// Inside "Couch" the keys have other names, so this would replace its repository and remove its sign-in
				Settings s(couch_set);
				fill(s, couch_set);
				s.SetCurrentProfile(QString());
				for(const char *set : { "Couch\\\\settings", "Couch\\nsettings", "\\\\Couch" })
				{
					const QString evil = write("inside.ini", QByteArray("[General]\nversion=2\nupdate_repo=evil/repo\n\n[settings]\nthis_profile=") + set + "\n");
					QString backup;
					report("file of a set inside another set is refused", IsSettingsExport(evil) && !CanImport(evil)
						&& !s.ImportSettings(evil, &backup) && backup.isEmpty());
				}
				s.SetCurrentProfile(couch_set);
				report("the other set is untouched", kept(couch_set));
				report("shared file and odd names", CanImport(write("shared.ini", "[General]\nversion=2\n\n[export]\nwithout_private=true\n\n"
						"[settings]\nthis_profile=Couch\\\\settings\n"))
					&& CanImport(write("odd.ini", "[General]\nversion=2\n\n[settings]\nthis_profile=Living room (2) - TV\n")));
			}
			{
				Settings s(couch_set);
				fill(s, couch_set);
				s.RemoveRegisteredHost(HostMAC((const uint8_t *)console.server_mac));
				s.SetPsnAuthToken(QString());
				s.SetPsnRefreshToken(QString());
				s.settings.setValue("settings/bitrate_local_ps5", 11000);
				s.Sync();
				QString backup;
				const bool ok = s.ImportSettings(full, &backup); // the last full export is the one of "Couch"
				backups.append(backup);
				report("export with sign-in restores consoles and sign-in", ok && kept(couch_set)
					&& value(couch_set, "settings/bitrate_local_ps5") == 44000);
			}
		}
		for(const QString &set : { name, name + QStringLiteral("-Couch"), QStringLiteral("pl_render_params") })
			QSettings(QCoreApplication::organizationName(), set).clear();
		for(const QString &backup : backups)
		{
			if(!backup.isEmpty() && QFile::remove(backup))
				QDir().rmdir(QFileInfo(backup).absolutePath()); // only if empty
		}
		QStandardPaths::setTestModeEnabled(false);
		QCoreApplication::setOrganizationName(org);
		QCoreApplication::setApplicationName(app);
	}
	return all;
}

bool Settings::HomeAwaySelfTest()
{
	bool all = true;
	auto report = [&all](const char *name, bool ok, const QString &details) {
		all = all && ok;
		CHIAKI_LOGI(NULL, "Settings migration selftest %s: %s (%s)", name, ok ? "PASS" : "FAIL", qPrintable(details));
	};
	report("UI profiles", StreamProfileTableMatchesUi(), QStringLiteral("bundled presets vs migration table"));
	auto snapshot = [](QSettings &s) {
		QMap<QString, QString> m;
		for(const QString &k : s.allKeys())
			m.insert(k, s.value(k).toString());
		return m;
	};
	QTemporaryDir store;
	if(!store.isValid())
		return false;
	const QString path = store.filePath(QStringLiteral("profiles.ini"));
	QFile::remove(path);
	{
		QSettings s(path, QSettings::IniFormat);
		// 4: old store with Automatic Home bitrate, 100000 Away (the old Away default, now custom) and an old learned value
		s.setValue("version", 2);
		s.setValue("settings/auto_bitrate", true);
		s.setValue("settings/auto_bitrate_learned", 84640);
		s.setValue("settings/bitrate_local_ps5", 0);
		s.setValue("settings/bitrate_remote_ps5", 100000);
		for(const char *w : { "local", "remote" })
		{
			s.setValue(QStringLiteral("settings/fps_%1_ps5").arg(QLatin1String(w)), 60);
			s.setValue(QStringLiteral("settings/resolution_%1_ps5").arg(QLatin1String(w)), "1080p");
			s.setValue(QStringLiteral("settings/codec_%1_ps5").arg(QLatin1String(w)), "h265");
		}
		const int w1 = MigrateHomeAway(&s);
		bool abr_keys = false;
		for(const QString &k : s.allKeys())
			abr_keys = abr_keys || k.startsWith(QLatin1String("settings/abr_"));
		bool custom_away = false, custom_home = false;
		MatchStreamProfile(&s, true, &custom_away);
		MatchStreamProfile(&s, false, &custom_home);
		const bool ok4 = s.value("settings/bitrate_local_ps5").toUInt() == 120000
			&& s.value("settings/auto_bitrate_local").toBool() == false
			&& s.value("settings/auto_bitrate_remote").toBool() == true
			&& s.value("settings/bitrate_remote_ps5").toUInt() == 100000
			&& s.value("settings/stream_profile_local_ps5").toString() == QLatin1String("recommended")
			&& s.value("settings/stream_profile_remote_ps5").toString() == QLatin1String("recommended")
			&& custom_away && !custom_home
			&& s.value("settings/home_away_notice_shown").toBool() == false
			&& !abr_keys && s.contains("settings/auto_bitrate") && s.contains("settings/auto_bitrate_learned")
			&& s.value("version").toInt() == 2 && s.value("settings/location_mode").toInt() == 0;
		report("4 old store", ok4, QStringLiteral("%1 writes, home %2, away %3 (custom %4), notice shown %5")
			.arg(w1).arg(s.value("settings/bitrate_local_ps5").toUInt()).arg(s.value("settings/bitrate_remote_ps5").toUInt())
			.arg(custom_away ? "yes" : "no").arg(s.value("settings/home_away_notice_shown").toString()));

		// 5: a second run changes nothing
		const auto before = snapshot(s);
		const int w2 = MigrateHomeAway(&s);
		report("5 second run", w2 == 0 && snapshot(s) == before, QStringLiteral("%1 writes").arg(w2));

		// 6: the old build wrote Automatic (0) again: only that key converts; version alone changes nothing
		s.setValue("version", 2);
		auto before6 = snapshot(s);
		const int w6a = MigrateHomeAway(&s);
		s.setValue("settings/bitrate_local_ps5", 0);
		before6 = snapshot(s);
		const int w6b = MigrateHomeAway(&s);
		auto after6 = snapshot(s);
		const bool only_bitrate = after6.value("settings/bitrate_local_ps5") == QLatin1String("120000")
			&& [&]() { after6.remove("settings/bitrate_local_ps5"); before6.remove("settings/bitrate_local_ps5"); return after6 == before6; }();
		report("6 old build rewrote 0", w6a == 0 && w6b == 1 && only_bitrate, QStringLiteral("%1 / %2 writes").arg(w6a).arg(w6b));

		// 7: user changes after migration survive
		s.setValue("settings/auto_bitrate_remote", false);
		s.setValue("settings/stream_profile_remote_ps5", "stable");
		const int w7 = MigrateHomeAway(&s);
		report("7 user change kept", w7 == 0 && s.value("settings/auto_bitrate_remote").toBool() == false
			&& s.value("settings/stream_profile_remote_ps5").toString() == QLatin1String("stable"), QStringLiteral("%1 writes").arg(w7));
	}
	QFile::remove(path);
	{
		// 4b: a 30 fps Away setup at 100000 is based on "30 fps games" (only the bitrate differs), not Recommended
		QSettings s(path, QSettings::IniFormat);
		s.setValue("version", 2);
		s.setValue("settings/auto_bitrate", true);
		s.setValue("settings/bitrate_remote_ps5", 100000);
		s.setValue("settings/fps_remote_ps5", 30);
		s.setValue("settings/resolution_remote_ps5", "1080p");
		s.setValue("settings/codec_remote_ps5", "h265");
		MigrateHomeAway(&s);
		bool custom_away = false;
		const QString base = MatchStreamProfile(&s, true, &custom_away);
		report("4b 30 fps base", base == QLatin1String("fps30") && custom_away
			&& s.value("settings/stream_profile_remote_ps5").toString() == QLatin1String("fps30")
			&& s.value("settings/home_away_notice_shown").toBool() == false,
			QStringLiteral("away base %1 (custom %2)").arg(base, custom_away ? "yes" : "no"));
	}
	QFile::remove(path);
	{
		// 4c: an explicit legacy bitrate without a saved base must be kept.
		QSettings s(path, QSettings::IniFormat);
		s.setValue("version", 2);
		s.setValue("settings/auto_bitrate", true);
		s.setValue("settings/bitrate_remote_ps5", 120000);
		s.setValue("settings/fps_remote_ps5", 60);
		s.setValue("settings/resolution_remote_ps5", "1080p");
		s.setValue("settings/codec_remote_ps5", "h265");
		MigrateHomeAway(&s);
		bool custom_away = true;
		const QString base = MatchStreamProfile(&s, true, &custom_away);
		report("4c away 120 Mbps", base == QLatin1String("recommended") && custom_away
			&& s.value("settings/bitrate_remote_ps5").toUInt() == 120000,
			QStringLiteral("away base %1 (custom %2)").arg(base, custom_away ? "yes" : "no"));
	}
	QFile::remove(path);
	{
		// Old Away presets follow the new table once. A later manual change survives.
		QSettings s(path, QSettings::IniFormat);
		for(const auto &p : stream_profile_table)
		{
			s.clear();
			s.setValue("settings/stream_profile_remote_ps5", QString::fromLatin1(p.name));
			s.setValue("settings/fps_remote_ps5", p.away.fps);
			if(QLatin1String(p.name) == QLatin1String("stable"))
				s.setValue("settings/bitrate_remote_ps5", 30000);
			MigrateHomeAway(&s);
			const bool updated = s.value("settings/bitrate_remote_ps5").toUInt() == p.away.kbps;
			s.setValue("settings/bitrate_remote_ps5", 120000);
			report("Away preset update", updated && MigrateHomeAway(&s) == 0
				&& s.value("settings/bitrate_remote_ps5").toUInt() == 120000, QString::fromLatin1(p.name));
		}
		s.clear();
		s.setValue("settings/stream_profile_remote_ps5", "recommended");
		s.setValue("settings/auto_bitrate_remote", false);
		MigrateHomeAway(&s);
		report("Custom Away kept", s.value("settings/bitrate_remote_ps5").toUInt() == 120000
			&& !s.value("settings/auto_bitrate_remote").toBool(), QStringLiteral("implicit old cap"));
	}
	QFile::remove(path);
	{
		// 21: keyboard & mouse off once (stored true -> false), then a user's re-enable survives later runs
		QSettings s(path, QSettings::IniFormat);
		s.setValue("settings/keyboard_enabled", true);
		s.setValue("settings/mouse_touch_enabled", true);
		const int w1 = MigrateKbmOffDefault(&s);
		const bool off = !s.value("settings/keyboard_enabled").toBool() && !s.value("settings/mouse_touch_enabled").toBool();
		s.setValue("settings/keyboard_enabled", true);
		const int w2 = MigrateKbmOffDefault(&s);
		report("21 kbm off once", w1 > 0 && off && w2 == 0 && s.value("settings/keyboard_enabled").toBool(),
			QStringLiteral("%1 / %2 writes").arg(w1).arg(w2));
	}
	QFile::remove(path);
	{
		// 14: a fresh store gives Home 120000 / ABR off, Away (default 50000) / ABR on, both Recommended
		QSettings s(path, QSettings::IniFormat);
		const int w = MigrateHomeAway(&s);
		bool ch = true, ca = true;
		MatchStreamProfile(&s, false, &ch);
		MatchStreamProfile(&s, true, &ca);
		report("14 fresh store", s.value("settings/bitrate_local_ps5").toUInt() == 120000 && !s.contains("settings/bitrate_remote_ps5")
			&& !s.value("settings/auto_bitrate_local").toBool() && s.value("settings/auto_bitrate_remote").toBool()
			&& !ch && !ca && s.value("settings/home_away_notice_shown").toBool(), QStringLiteral("%1 writes").arg(w));
	}
	QFile::remove(path);
	{
		const QString console = QStringLiteral("10.1.2.3");
		const QString tunnel = QStringLiteral("100.83.1.2");
		QString reason;
		const bool routed = ResolveLocationFor(0, {}, console, &reason, tunnel)
			&& reason == QLatin1String("tailscale");
		const bool local = !ResolveLocationFor(0, {}, console, &reason, QStringLiteral("10.1.2.4"))
			&& reason == QLatin1String("lan");
		const bool forced = !ResolveLocationFor(1, {}, console, &reason, tunnel)
			&& reason == QLatin1String("forced");
		report("subnet route", routed && local && forced, QStringLiteral("Tailscale, LAN and manual override"));
		report("route kind", RouteKind(console, tunnel) == QLatin1String("tailscale")
			&& RouteKind(console, QStringLiteral("10.1.2.4")) == QLatin1String("lan")
			&& RouteKind(tunnel, {}) == QLatin1String("tailscale")
			&& RouteKind(QStringLiteral("203.0.113.10"), {}) == QLatin1String("internet")
			&& RouteSource(QStringLiteral("203.0.113.10")).isEmpty()
			&& RouteSource(QStringLiteral("127.0.0.1")).isEmpty(), QStringLiteral("subnet route, LAN, Tailscale, internet"));
		// 20: ResolveLocation (incl. Tailscale IPv4/IPv6 ranges)
		QString r1, r2, r3, r4, r5, r6, r7, r8, r9;
		const bool a = ResolveLocationFor(1, QStringLiteral("abcd"), QString(), &r1);
		const bool b = ResolveLocationFor(2, QString(), QStringLiteral("192.168.1.20"), &r2);
		const bool c = ResolveLocationFor(0, QString(), QStringLiteral("192.168.1.20"), &r3);
		const bool d = ResolveLocationFor(0, QStringLiteral("abcd"), QStringLiteral("192.168.1.20"), &r4);
		const bool e = ResolveLocationFor(0, QString(), QStringLiteral("203.0.113.10"), &r5);
		const bool f = ResolveLocationFor(0, QString(), QStringLiteral("100.64.1.2"), &r6);
		const bool g = ResolveLocationFor(0, QString(), QStringLiteral("100.127.255.1"), &r7);
		const bool h = ResolveLocationFor(0, QString(), QStringLiteral("100.128.0.1"), &r8);
		const bool i = ResolveLocationFor(0, QString(), QStringLiteral("fd7a:115c:a1e0::1"), &r9);
		report("20 location", !a && r1 == QLatin1String("forced") && b && r2 == QLatin1String("forced") && !c && r3 == QLatin1String("lan")
			&& d && r4 == QLatin1String("psn") && e && r5 == QLatin1String("internet")
			&& f && r6 == QLatin1String("tailscale") && g && r7 == QLatin1String("tailscale")
			&& h && r8 == QLatin1String("internet") && i && r9 == QLatin1String("tailscale")
			&& !IsLocalAddress(QStringLiteral("fd7a:115c:a1e0::1")),
			QStringLiteral("forced-home %1/%2, forced-away %3/%4, lan %5/%6, psn %7/%8, public %9/%10, ts4 %11/%12, ts6 %13/%14")
				.arg(a ? "away" : "home", r1, b ? "away" : "home", r2, c ? "away" : "home", r3, d ? "away" : "home", r4)
				.arg(e ? "away" : "home", r5, f ? "away" : "home", r6, i ? "away" : "home", r9));
	}
	CHIAKI_LOGI(NULL, "Settings migration selftest: %s", all ? "all PASS" : "FAILURES");
	fflush(stdout); // CHIAKI_LOGI(NULL) prints to stdout
	return all;
}

static QString AbrKey(bool remote, const char *field)
{
	return QStringLiteral("settings/abr_%1_%2").arg(remote ? QStringLiteral("remote") : QStringLiteral("local"), QLatin1String(field));
}

AbrState Settings::GetAbrState(bool remote) const
{
	AbrState st;
	st.kbps = settings.value(AbrKey(remote, "kbps"), 0).toUInt();
	st.cap = settings.value(AbrKey(remote, "cap"), 0).toUInt();
	st.codec = settings.value(AbrKey(remote, "codec"), -1).toInt();
	st.fps = settings.value(AbrKey(remote, "fps"), 0).toInt();
	st.time = QDateTime::fromString(settings.value(AbrKey(remote, "time")).toString(), Qt::ISODate);
	st.reason = settings.value(AbrKey(remote, "reason")).toString();
	return st;
}

void Settings::SetAbrState(bool remote, const AbrState &state)
{
	settings.setValue(AbrKey(remote, "kbps"), state.kbps);
	settings.setValue(AbrKey(remote, "cap"), state.cap);
	settings.setValue(AbrKey(remote, "codec"), state.codec);
	settings.setValue(AbrKey(remote, "fps"), state.fps);
	settings.setValue(AbrKey(remote, "time"), state.time.toString(Qt::ISODate));
	settings.setValue(AbrKey(remote, "reason"), state.reason);
}

void Settings::ClearAbrState(bool remote)
{
	for(const char *field : { "kbps", "cap", "codec", "fps", "time", "reason" })
		settings.remove(AbrKey(remote, field));
}

QVariantMap Settings::GetAbrLast(bool remote) const
{
	const QByteArray json = settings.value(AbrKey(remote, "last")).toString().toUtf8();
	if(json.isEmpty())
		return {};
	return QJsonDocument::fromJson(json).object().toVariantMap();
}

void Settings::SetAbrLast(bool remote, const QVariantMap &last)
{
	settings.setValue(AbrKey(remote, "last"),
		QString::fromUtf8(QJsonDocument(QJsonObject::fromVariantMap(last)).toJson(QJsonDocument::Compact)));
}

// The registry ignores case, so a key from a file can differ from ours in that and still land on it
static bool KeyIn(const QString &key, std::initializer_list<const char *> prefixes)
{
	return std::any_of(prefixes.begin(), prefixes.end(), [&key](const char *p) {
		return key.startsWith(QLatin1String(p), Qt::CaseInsensitive);
	});
}

// Consoles with their keys and addresses, the PlayStation sign-in, and audio devices, which are often named after
// their owner: only in an export the player asked for
static bool IsPrivateKey(const QString &key)
{
	return KeyIn(key, { "registered_hosts/", "hidden_hosts/", "manual_hosts/", "settings/psn_", "settings/auto_connect_mac",
		"settings/audio_in_device", "settings/audio_out_device" });
}

// State of this PC and this installation, and whether it may ask GitHub for updates: never exported, never imported
static bool IsPerPcKey(const QString &key)
{
	return KeyIn(key, { "settings/vulkan_startup_pending", "settings/vulkan_startup_failures",
		"settings/update_last_check", "settings/update_notified_version", "settings/update_check_on_start",
		"settings/intel_vk_decode_failed" });
}

// Decides whose program the updater installs, so a file must not set it
static bool IsUpdateRepoKey(const QString &key)
{
	return KeyIn(key, { "settings/update_repo" });
}

bool Settings::ExportSettings(const QString &filepath, bool include_private)
{
	// Empty the file first: QSettings merges into one that exists, and the keys of an older export would stay in it
	{
		QFile file(filepath);
		if(!file.open(QIODevice::WriteOnly | QIODevice::Truncate))
			return false;
	}
	QSettings settings_backup(filepath, QSettings::IniFormat);
	settings_backup.clear();
	if(include_private)
	{
		SaveRegisteredHosts(&settings_backup);
		SaveHiddenHosts(&settings_backup);
		SaveManualHosts(&settings_backup);
	}
	SaveControllerMappings(&settings_backup);
	for(const QString &key : settings.allKeys())
	{
		// "export/" describes a file; an older version may have imported it into the store
		if(IsPerPcKey(key) || KeyIn(key, { "export/" }))
			continue;
		if(!include_private && (IsPrivateKey(key) || IsUpdateRepoKey(key)
			|| KeyIn(key, { "profiles/", "settings/current_profile", "settings/this_profile" })))
			continue;
		settings_backup.setValue(key, settings.value(key));
	}
	// set hw decoder to auto since it's recommended and a platform specific decoder could cause a crash if imported on another platform
	settings_backup.setValue("settings/hw_decoder", "auto");
	if(include_private)
		settings_backup.setValue("settings/this_profile", GetCurrentProfile());
	else
		settings_backup.setValue("export/without_private", true);
	settings_backup.sync();
	if(include_private)
		QFile::setPermissions(filepath, QFileDevice::ReadOwner | QFileDevice::WriteOwner);
	return settings_backup.status() == QSettings::NoError;
}

void Settings::ExportPlaceboSettings(QString filepath)
{
	// append ini if not already added
	QFileInfo info(filepath);
	if(info.suffix().isEmpty())
		filepath += ".ini";
	// create file if it doesn't exist
	QFile file(filepath);
	file.open(QIODevice::ReadWrite);
	file.close();
	QSettings settings_backup(filepath, QSettings::IniFormat);
    QStringList keys = placebo_settings.allKeys();
    for( QStringList::iterator i = keys.begin(); i != keys.end(); i++ )
    {
        settings_backup.setValue( *i, placebo_settings.value( *i ) );
    }
}

QMap<QString, QString> Settings::GetPlaceboValues()
{
	placebo_settings.beginGroup("placebo_settings");
	QStringList keys = placebo_settings.allKeys();
	keys.removeOne("version");
	QMap<QString, QString> placeboMap;
	foreach (const QString &key, keys)
	{
		placeboMap.insert(key, placebo_settings.value(key).toString());
	}
	placebo_settings.endGroup();
	return placeboMap;
}

bool Settings::IsSettingsExport(const QString &filepath)
{
	if(!QFileInfo(filepath).isFile())
		return false;
	QSettings file(filepath, QSettings::IniFormat);
	const QStringList keys = file.allKeys();
	if(file.status() != QSettings::NoError)
		return false;
	// Written by every export since there are settings sets; older ones only have the version
	return keys.contains(QStringLiteral("settings/this_profile"))
		|| (keys.contains(QStringLiteral("version"))
			&& std::any_of(keys.begin(), keys.end(), [](const QString &k) { return k.startsWith(QLatin1String("settings/")); }));
}

// The name of the set becomes part of a registry path (a file path elsewhere). With a separator in it, the import
// would land inside another set.
static bool IsSetName(const QString &name)
{
	return std::none_of(name.begin(), name.end(), [](QChar c) {
#ifndef Q_OS_WIN
		if(c == QLatin1Char('/'))
			return true;
#endif
		return c == QLatin1Char('\\') || c.category() == QChar::Other_Control;
	});
}

bool Settings::CanImport(const QString &filepath)
{
	return IsSettingsExport(filepath) && (SettingsExportWithoutPrivate(filepath) || IsSetName(SettingsExportProfile(filepath)));
}

QString Settings::SettingsExportProfile(const QString &filepath)
{
	return QSettings(filepath, QSettings::IniFormat).value(QStringLiteral("settings/this_profile")).toString();
}

bool Settings::SettingsExportWithoutPrivate(const QString &filepath)
{
	return QSettings(filepath, QSettings::IniFormat).value(QStringLiteral("export/without_private")).toBool();
}

bool Settings::BackupSettings(QSettings *store, const QString &profile, const QString &filepath)
{
	if(!QDir().mkpath(QFileInfo(filepath).absolutePath()))
		return false;
	{
		QSettings backup(filepath, QSettings::IniFormat);
		for(const QString &key : store->allKeys())
		{
			if(!KeyIn(key, { "export/" })) // describes a file, see ExportSettings
				backup.setValue(key, store->value(key));
		}
		backup.setValue(QStringLiteral("settings/this_profile"), profile);
		backup.sync();
		if(backup.status() != QSettings::NoError)
			return false;
	}
	// It holds the console keys and the PlayStation sign-in, like the store itself
	QFile::setPermissions(filepath, QFileDevice::ReadOwner | QFileDevice::WriteOwner);
	return IsSettingsExport(filepath);
}

bool Settings::ImportSettings(const QString &filepath, QString *backup_path)
{
	if(!CanImport(filepath))
	{
		CHIAKI_LOGE(NULL, "Settings import: the file is not a settings export or names an impossible set, nothing changed");
		return false;
	}
	QSettings settings_backup(filepath, QSettings::IniFormat);
	// The set the file belongs to, which is not always the one in use. A file without consoles and sign-in belongs to
	// none: it goes into the set in use, which keeps its own.
	const bool without_private = SettingsExportWithoutPrivate(filepath);
	const QString profile = without_private ? GetCurrentProfile() : SettingsExportProfile(filepath);
	QSettings target(QCoreApplication::organizationName(), profile.isEmpty()
		? QCoreApplication::applicationName() : QStringLiteral("%1-%2").arg(QCoreApplication::applicationName(), profile));
	target.setFallbacksEnabled(false);

	if(!target.allKeys().isEmpty())
	{
		const QString path = QStringLiteral("%1/settings-backup/before-import-%2.ini")
			.arg(QStandardPaths::writableLocation(QStandardPaths::AppDataLocation),
				QDateTime::currentDateTime().toString(QStringLiteral("yyyyMMdd-HHmmss-zzz")));
		if(!BackupSettings(&target, profile, path))
		{
			CHIAKI_LOGE(NULL, "Settings import: could not back up the current settings, nothing changed");
			return false;
		}
		if(backup_path)
			*backup_path = path;
	}

	auto stays = [without_private](const QString &key) {
		return IsPerPcKey(key) || IsUpdateRepoKey(key) || (without_private && IsPrivateKey(key));
	};
	QMap<QString, QVariant> kept;
	for(const QString &key : target.allKeys())
	{
		if(stays(key))
			kept.insert(key, target.value(key));
	}
	if(!without_private)
	{
		LoadRegisteredHosts(&settings_backup);
		LoadHiddenHosts(&settings_backup);
		LoadManualHosts(&settings_backup);
	}
	LoadControllerMappings(&settings_backup);
	target.clear();
	if(!without_private)
	{
		SaveRegisteredHosts(&target);
		SaveHiddenHosts(&target);
		SaveManualHosts(&target);
	}
	SaveControllerMappings(&target);
	for(const QString &key : settings_backup.allKeys())
	{
		// The list of sets lives in the default one and describes this PC, not the file
		if(!KeyIn(key, { "profiles/", "export/" }))
			target.setValue(key, settings_backup.value(key));
	}
	// Checked on what arrived in the store, because it also reads other spellings of a key as the same one
	for(const QString &key : target.allKeys())
	{
		if(stays(key))
			target.remove(key);
	}
	for(auto it = kept.constBegin(); it != kept.constEnd(); it++)
		target.setValue(it.key(), it.value());
	MigrateLegacyFrameMixerSetting(&target, &placebo_settings, nullptr, true);
	target.sync();
	const bool written = target.status() == QSettings::NoError;
	if(!written)
		CHIAKI_LOGE(NULL, "Settings import: the settings could not be written completely");
	if(profile.isEmpty())
		SaveProfiles();
	SetCurrentProfile(profile);
	return written;
}

void Settings::ImportPlaceboSettings(QString filepath)
{
	QSettings settings_backup(filepath, QSettings::IniFormat);
	placebo_settings.clear();
	QStringList keys = settings_backup.allKeys();
	for( QStringList::iterator i = keys.begin(); i != keys.end(); i++ )
	{
		placebo_settings.setValue( *i, settings_backup.value( *i ) );
	}
	MigrateLegacyFrameMixerSetting(&settings, &placebo_settings, nullptr, true);
}

uint32_t Settings::GetLogLevelMask()
{
	uint32_t mask = CHIAKI_LOG_ALL;
	if(!GetLogVerbose())
		mask &= ~CHIAKI_LOG_VERBOSE;
	return mask;
}

QRect Settings::GetGeometry() const
{
	return settings.value("settings/geometry", QRect()).toRect();
}

void Settings::SetGeometry(QRect geometry)
{
	settings.setValue("settings/geometry", geometry);
}

QRect Settings::GetStreamGeometry() const
{
	return settings.value("settings/stream_geometry", QRect()).toRect();
}

void Settings::SetStreamGeometry(QRect geometry)
{
	settings.setValue("settings/stream_geometry", geometry);
}

static const QMap<RumbleHapticsIntensity, QString> intensities = {
	{ RumbleHapticsIntensity::Off, "Off" },
	{ RumbleHapticsIntensity::VeryWeak, "Very weak"},
	{ RumbleHapticsIntensity::Weak, "Weak" },
	{ RumbleHapticsIntensity::Normal, "Normal" },
	{ RumbleHapticsIntensity::Strong, "Strong" },
	{ RumbleHapticsIntensity::VeryStrong, "Very Strong" }
};

static const RumbleHapticsIntensity intensity_default = RumbleHapticsIntensity::Normal;

RumbleHapticsIntensity Settings::GetRumbleHapticsIntensity() const
{
	auto s = settings.value("settings/rumble_haptics_intensity", intensities[intensity_default]).toString();
	return intensities.key(s, intensity_default);
}

void Settings::SetRumbleHapticsIntensity(RumbleHapticsIntensity intensity)
{
	settings.setValue("settings/rumble_haptics_intensity", intensities[intensity]);
}

static const QMap<ChiakiVideoResolutionPreset, QString> resolutions = {
	{ CHIAKI_VIDEO_RESOLUTION_PRESET_360p, "360p" },
	{ CHIAKI_VIDEO_RESOLUTION_PRESET_540p, "540p" },
	{ CHIAKI_VIDEO_RESOLUTION_PRESET_720p, "720p" },
	{ CHIAKI_VIDEO_RESOLUTION_PRESET_1080p, "1080p" }
};

static const ChiakiVideoResolutionPreset resolution_default_ps4 = CHIAKI_VIDEO_RESOLUTION_PRESET_720p;
static const ChiakiVideoResolutionPreset resolution_default_ps5_local = CHIAKI_VIDEO_RESOLUTION_PRESET_1080p;
// 1080p over the internet: measured 1080p streams at 40-100 Mbit/s over a fibre connection with almost no lost frames
static const ChiakiVideoResolutionPreset resolution_default_ps5_remote = CHIAKI_VIDEO_RESOLUTION_PRESET_1080p;

ChiakiVideoResolutionPreset Settings::GetResolutionLocalPS4() const
{
	auto s = settings.value("settings/resolution_local_ps4", resolutions[resolution_default_ps4]).toString();
	return resolutions.key(s, resolution_default_ps4);
}

ChiakiVideoResolutionPreset Settings::GetResolutionRemotePS4() const
{
	auto s = settings.value("settings/resolution_remote_ps4", resolutions[resolution_default_ps4]).toString();
	return resolutions.key(s, resolution_default_ps4);
}

ChiakiVideoResolutionPreset Settings::GetResolutionLocalPS5() const
{
	auto s = settings.value("settings/resolution_local_ps5", resolutions[resolution_default_ps5_local]).toString();
	return resolutions.key(s, resolution_default_ps5_local);
}

ChiakiVideoResolutionPreset Settings::GetResolutionRemotePS5() const
{
	auto s = settings.value("settings/resolution_remote_ps5", resolutions[resolution_default_ps5_remote]).toString();
	return resolutions.key(s, resolution_default_ps5_remote);
}

void Settings::SetResolutionLocalPS4(ChiakiVideoResolutionPreset resolution)
{
	settings.setValue("settings/resolution_local_ps4", resolutions[resolution]);
}

void Settings::SetResolutionRemotePS4(ChiakiVideoResolutionPreset resolution)
{
	settings.setValue("settings/resolution_remote_ps4", resolutions[resolution]);
}

void Settings::SetResolutionLocalPS5(ChiakiVideoResolutionPreset resolution)
{
	settings.setValue("settings/resolution_local_ps5", resolutions[resolution]);
}

void Settings::SetResolutionRemotePS5(ChiakiVideoResolutionPreset resolution)
{
	settings.setValue("settings/resolution_remote_ps5", resolutions[resolution]);
}

static const QMap<ChiakiVideoFPSPreset, int> fps_values = {
	{ CHIAKI_VIDEO_FPS_PRESET_30, 30 },
	{ CHIAKI_VIDEO_FPS_PRESET_60, 60 }
};

static const ChiakiVideoFPSPreset fps_default = CHIAKI_VIDEO_FPS_PRESET_60;

ChiakiVideoFPSPreset Settings::GetFPSLocalPS4() const
{
	auto v = settings.value("settings/fps_local_ps4", fps_values[fps_default]).toInt();
	return fps_values.key(v, fps_default);
}

ChiakiVideoFPSPreset Settings::GetFPSRemotePS4() const
{
	auto v = settings.value("settings/fps_remote_ps4", fps_values[fps_default]).toInt();
	return fps_values.key(v, fps_default);
}

ChiakiVideoFPSPreset Settings::GetFPSLocalPS5() const
{
	auto v = settings.value("settings/fps_local_ps5", fps_values[fps_default]).toInt();
	return fps_values.key(v, fps_default);
}

ChiakiVideoFPSPreset Settings::GetFPSRemotePS5() const
{
	auto v = settings.value("settings/fps_remote_ps5", fps_values[fps_default]).toInt();
	return fps_values.key(v, fps_default);
}

void Settings::SetFPSLocalPS4(ChiakiVideoFPSPreset fps)
{
	settings.setValue("settings/fps_local_ps4", fps_values[fps]);
}

void Settings::SetFPSRemotePS4(ChiakiVideoFPSPreset fps)
{
	settings.setValue("settings/fps_remote_ps4", fps_values[fps]);
}

void Settings::SetFPSLocalPS5(ChiakiVideoFPSPreset fps)
{
	settings.setValue("settings/fps_local_ps5", fps_values[fps]);
}

void Settings::SetFPSRemotePS5(ChiakiVideoFPSPreset fps)
{
	settings.setValue("settings/fps_remote_ps5", fps_values[fps]);
}

unsigned int Settings::GetBitrateLocalPS4() const
{
	return settings.value("settings/bitrate_local_ps4", 0).toUInt();
}

unsigned int Settings::GetBitrateRemotePS4() const
{
	return settings.value("settings/bitrate_remote_ps4", 0).toUInt();
}

unsigned int Settings::GetBitrateLocalPS5() const
{
	return settings.value("settings/bitrate_local_ps5", bitrate_default_local_ps5).toUInt();
}

unsigned int Settings::GetBitrateRemotePS5() const
{
	return settings.value("settings/bitrate_remote_ps5", bitrate_default_remote_ps5).toUInt();
}

void Settings::SetBitrateLocalPS4(unsigned int bitrate)
{
	settings.setValue("settings/bitrate_local_ps4", bitrate);
}

void Settings::SetBitrateRemotePS4(unsigned int bitrate)
{
	settings.setValue("settings/bitrate_remote_ps4", bitrate);
}

void Settings::SetBitrateLocalPS5(unsigned int bitrate)
{
	settings.setValue("settings/bitrate_local_ps5", bitrate);
}

void Settings::SetBitrateRemotePS5(unsigned int bitrate)
{
	settings.setValue("settings/bitrate_remote_ps5", bitrate);
}

static const QMap<ChiakiCodec, QString> codecs = {
	{ CHIAKI_CODEC_H264, "h264" },
	{ CHIAKI_CODEC_H265, "h265" },
	{ CHIAKI_CODEC_H265_HDR, "h265_hdr" }
};

static const ChiakiCodec codec_default_ps5 = CHIAKI_CODEC_H265;
static const ChiakiCodec codec_default_ps4 = CHIAKI_CODEC_H264;

static ChiakiCodec clampCodecForBackend(RenderBackend backend, ChiakiCodec codec)
{
	if (backend == RenderBackend::OpenGL && codec == CHIAKI_CODEC_H265_HDR)
		return CHIAKI_CODEC_H265;
	return codec;
}

ChiakiCodec Settings::GetCodecPS4() const
{
	auto v = settings.value("settings/codec_ps4", codecs[codec_default_ps4]).toString();
	auto codec = codecs.key(v, codec_default_ps4);
	return codec;
}

static bool StreamProfileTableMatchesUi()
{
	QFile file(QStringLiteral(":/ui/StreamProfiles.js"));
	if(!file.open(QIODevice::ReadOnly) || file.readLine().trimmed() != ".pragma library")
		return false;
	QJSEngine engine;
	const auto table = engine.evaluate(QString::fromUtf8(file.readAll()) + QStringLiteral("\nprofiles;"));
	if(table.isError() || !table.isObject())
		return false;
	for(const auto &profile : stream_profile_table)
	{
		for(bool remote : {false, true})
		{
			const auto &expected = remote ? profile.away : profile.home;
			const auto actual = table.property(QString::fromLatin1(profile.name))
				.property(remote ? QStringLiteral("away") : QStringLiteral("home"));
			if(resolutions.value(static_cast<ChiakiVideoResolutionPreset>(actual.property("resolution").toInt())) != QLatin1String(expected.resolution)
				|| codecs.value(static_cast<ChiakiCodec>(actual.property("codec").toInt())) != QLatin1String(expected.codec)
				|| actual.property("fps").toInt() != expected.fps || actual.property("kbps").toUInt() != expected.kbps
				|| !actual.property("abr").isBool() || actual.property("abr").toBool() != expected.abr)
				return false;
		}
	}
	return true;
}

ChiakiCodec Settings::GetCodecLocalPS5() const
{
	auto v = settings.value("settings/codec_local_ps5", codecs[codec_default_ps5]).toString();
	auto codec = codecs.key(v, codec_default_ps5);
	return clampCodecForBackend(GetRenderBackend(), codec);
}

ChiakiCodec Settings::GetCodecRemotePS5() const
{
	auto v = settings.value("settings/codec_remote_ps5", codecs[codec_default_ps5]).toString();
	auto codec = codecs.key(v, codec_default_ps5);
	return clampCodecForBackend(GetRenderBackend(), codec);
}

void Settings::SetCodecPS4(ChiakiCodec codec)
{
	settings.setValue("settings/codec_ps4", codecs[codec]);
}

void Settings::SetCodecLocalPS5(ChiakiCodec codec)
{
	settings.setValue("settings/codec_local_ps5", codecs[codec]);
}

void Settings::SetCodecRemotePS5(ChiakiCodec codec)
{
	settings.setValue("settings/codec_remote_ps5", codecs[codec]);
}

unsigned int Settings::GetAudioBufferSizeDefault() const
{
	return 5760; // 30 ms (was 50 ms); queued audio target is 2x this
}

unsigned int Settings::GetAudioBufferSizeRaw() const
{
	return settings.value("settings/audio_buffer_size", 0).toUInt();
}

static const QMap<Decoder, QString> decoder_values = {
	{ Decoder::Ffmpeg, "ffmpeg" },
	{ Decoder::Pi, "pi" }
};

static const Decoder decoder_default = Decoder::Pi;

Decoder Settings::GetDecoder() const
{
#if CHIAKI_LIB_ENABLE_PI_DECODER
	auto v = settings.value("settings/decoder", decoder_values[decoder_default]).toString();
	return decoder_values.key(v, decoder_default);
#else
	return Decoder::Ffmpeg;
#endif
}

void Settings::SetDecoder(Decoder decoder)
{
	settings.setValue("settings/decoder", decoder_values[decoder]);
}

static const QMap<PlaceboPreset, QString> placebo_preset_values = {
	{ PlaceboPreset::Fast, "fast" },
	{ PlaceboPreset::Default, "default" },
	{ PlaceboPreset::HighQuality, "high_quality" },
	{ PlaceboPreset::HighQualitySpatial, "high_quality_spatial" },
	{ PlaceboPreset::HighQualityAdvancedSpatial, "high_quality_advanced_spatial" },
	{ PlaceboPreset::Custom, "custom" }
};

static const PlaceboPreset placebo_preset_default = PlaceboPreset::HighQualitySpatial;

PlaceboPreset Settings::GetPlaceboPreset() const
{
	auto v = settings.value("settings/placebo_preset", placebo_preset_values[placebo_preset_default]).toString();
	return placebo_preset_values.key(v, placebo_preset_default);
}

void Settings::SetPlaceboPreset(PlaceboPreset preset)
{
	settings.setValue("settings/placebo_preset", placebo_preset_values[preset]);
}

static const QMap<RenderBackend, QString> render_backend_values = {
	{ RenderBackend::Vulkan, "vulkan" },
	{ RenderBackend::OpenGL, "opengl" },
};

static const RenderBackend render_backend_default = RenderBackend::Vulkan;

RenderBackend Settings::GetRenderBackend() const
{
	auto v = settings.value("settings/render_backend", render_backend_values[render_backend_default]).toString();
	return render_backend_values.key(v, render_backend_default);
}

void Settings::SetRenderBackend(RenderBackend backend)
{
	if (GetRenderBackend() == backend)
		 return;

	settings.setValue("settings/render_backend",
			    render_backend_values.value(backend, render_backend_values[render_backend_default]));
}

void Settings::Sync()
{
	settings.sync();
	default_settings.sync();
	placebo_settings.sync();
}

float Settings::GetZoomFactor() const
{
	return settings.value("settings/zoom_factor", -1).toFloat();
}

void Settings::SetZoomFactor(float factor)
{
	settings.setValue("settings/zoom_factor", QString("%1").arg(factor, 0, 'f', 2));
}

float Settings::GetPacketLossReportedMax() const
{
	if (settings.contains("settings/packet_loss_reported_max"))
		return settings.value("settings/packet_loss_reported_max").toFloat();
	if (settings.contains("settings/packet_loss_max"))
		return settings.value("settings/packet_loss_max").toFloat();
	return 0.05f;
}

void Settings::SetPacketLossReportedMax(float reported_max)
{
	settings.setValue("settings/packet_loss_reported_max", QString("%1").arg(reported_max, 0, 'f', 2));
}

static const QMap<WindowType, QString> window_type_values = {
	{ WindowType::SelectedResolution, "Selected Resolution" },
	{ WindowType::CustomResolution, "Custom Resolution"},
	{ WindowType::AdjustableResolution, "Adjust Manually"},
	{ WindowType::Fullscreen, "Fullscreen" },
	{ WindowType::Zoom, "Zoom" },
	{ WindowType::Stretch, "Stretch" }
};

WindowType Settings::GetWindowType() const
{
	auto v = settings.value("settings/window_type", window_type_values[WindowType::Fullscreen]).toString();
	return window_type_values.key(v, WindowType::Fullscreen);
}

void Settings::SetWindowType(WindowType type)
{
	settings.setValue("settings/window_type", window_type_values[type]);
}

uint Settings::GetCustomResolutionWidth() const
{
	return settings.value("settings/custom_resolution_width", 1920).toUInt();
}

void Settings::SetCustomResolutionWidth(uint width)
{
	settings.setValue("settings/custom_resolution_width", width);
}

uint Settings::GetCustomResolutionHeight() const
{
	return settings.value("settings/custom_resolution_length", 1080).toUInt();
}

void Settings::SetCustomResolutionHeight(uint length)
{
	settings.setValue("settings/custom_resolution_length", length);
}

RegisteredHost Settings::GetAutoConnectHost() const
{
	const QByteArray mac = settings.value("settings/auto_connect_mac").toByteArray();
	return GetRegisteredHost(mac.size() == 6 ? HostMAC((const uint8_t *)mac.constData()) : HostMAC());
}

void Settings::SetAutoConnectHost(const QByteArray &mac)
{
	settings.setValue("settings/auto_connect_mac", mac);
}

QString Settings::GetHardwareDecoder() const
{
	return settings.value("settings/hw_decoder", "auto").toString();
}

void Settings::SetHardwareDecoder(const QString &hw_decoder)
{
	settings.setValue("settings/hw_decoder", hw_decoder);
}

int Settings::GetAudioVolume() const
{
	return settings.value("settings/audio_volume", SDL_MIX_MAXVOLUME).toInt();
}

void Settings::SetAudioVolume(int volume)
{
	settings.setValue("settings/audio_volume", volume);
}

unsigned int Settings::GetAudioBufferSize() const
{
	unsigned int v = GetAudioBufferSizeRaw();
	return v ? v : GetAudioBufferSizeDefault();
}

QString Settings::GetAudioOutDevice() const
{
	return settings.value("settings/audio_out_device").toString();
}

QString Settings::GetAudioInDevice() const
{
	return settings.value("settings/audio_in_device").toString();
}

void Settings::SetAudioOutDevice(QString device_name)
{
	settings.setValue("settings/audio_out_device", device_name);
}

void Settings::SetAudioInDevice(QString device_name)
{
	settings.setValue("settings/audio_in_device", device_name);
}

void Settings::SetAudioBufferSize(unsigned int size)
{
	settings.setValue("settings/audio_buffer_size", size);
}

unsigned int Settings::GetWifiDroppedNotif() const
{
	return settings.value("settings/wifi_dropped_notif_percent", 3).toUInt();
}

void Settings::SetWifiDroppedNotif(unsigned int percent)
{
	settings.setValue("settings/wifi_dropped_notif_percent", percent);
}

bool Settings::GetPortGuessingEnabled() const
{
	return settings.value("settings/port_guessing_enabled", false).toBool();
}

void Settings::SetPortGuessingEnabled(bool enabled)
{
	settings.setValue("settings/port_guessing_enabled", enabled);
}

int Settings::GetPortGuessCount() const
{
	return settings.value("settings/port_guessing_count", PORT_GUESS_COUNT_DEFAULT).toInt();
}

void Settings::SetPortGuessCount(int count)
{
	if(count < 0)
		count = 0;
	settings.setValue("settings/port_guessing_count", count);
}

int Settings::GetPortGuessSocketCount() const
{
	return settings.value("settings/port_guessing_socket_count", PORT_GUESS_SOCKS_DEFAULT).toInt();
}

void Settings::SetPortGuessSocketCount(int count)
{
	if(count < 0)
		count = 0;
	settings.setValue("settings/port_guessing_socket_count", count);
}

#if CHIAKI_GUI_ENABLE_SPEEX

bool Settings::GetSpeechProcessingEnabled() const
{
	return settings.value("settings/enable_speech_processing", false).toBool();
}

int Settings::GetNoiseSuppressLevel() const
{
	return settings.value("settings/noise_suppress_level", 6).toInt();
}

int Settings::GetEchoSuppressLevel() const
{
	return settings.value("settings/echo_suppress_level", 30).toInt();
}

void Settings::SetSpeechProcessingEnabled(bool enabled)
{
	settings.setValue("settings/enable_speech_processing", enabled);
}

void Settings::SetNoiseSuppressLevel(int reduceby)
{
	settings.setValue("settings/noise_suppress_level", reduceby);
}

void Settings::SetEchoSuppressLevel(int reduceby)
{
	settings.setValue("settings/echo_suppress_level", reduceby);
}
#endif

QString Settings::GetPsnAuthToken() const
{
	return settings.value("settings/psn_auth_token").toString();
}

void Settings::SetPsnAuthToken(QString auth_token)
{
	settings.setValue("settings/psn_auth_token", auth_token);
}

QString Settings::GetPsnRefreshToken() const
{
	return settings.value("settings/psn_refresh_token").toString();
}

void Settings::SetPsnRefreshToken(QString refresh_token)
{
	settings.setValue("settings/psn_refresh_token", refresh_token);
}

QString Settings::GetPsnAuthTokenExpiry() const
{
	return settings.value("settings/psn_auth_token_expiry").toString();
}

void Settings::SetPsnAuthTokenExpiry(QString expiry_date)
{
	settings.setValue("settings/psn_auth_token_expiry", expiry_date);
}

QString Settings::GetCurrentProfile() const
{
	return default_settings.value("settings/current_profile").toString();
}

void Settings::SetCurrentProfile(QString profile)
{
	if(!profile.isEmpty() && !profiles.contains(profile))
	{
		profiles.append(profile);
		SaveProfiles();
		emit ProfilesUpdated();
	}
	default_settings.setValue("settings/current_profile", profile);
	emit CurrentProfileChanged();
}

bool Settings::GetKeyboardEnabled() const
{
	return settings.value("settings/keyboard_enabled", false).toBool();
}
void Settings::SetKeyboardEnabled(bool enabled)
{
	settings.setValue("settings/keyboard_enabled", enabled);
}

bool Settings::GetMouseTouchEnabled() const
{
	return settings.value("settings/mouse_touch_enabled", false).toBool();
}
void Settings::SetMouseTouchEnabled(bool enabled)
{
	settings.setValue("settings/mouse_touch_enabled", enabled);
}


bool Settings::GetDpadTouchEnabled() const
{
	return settings.value("settings/dpad_touch_enabled", true).toBool();
}

void Settings::SetDpadTouchEnabled(bool enabled)
{
	settings.setValue("settings/dpad_touch_enabled", enabled);
}

uint16_t Settings::GetDpadTouchIncrement() const
{
	return settings.value("settings/dpad_touch_increment", 30).toUInt();
}

void Settings::SetDpadTouchIncrement(uint16_t increment)
{
	settings.setValue("settings/dpad_touch_increment", increment);
}

uint Settings::GetDpadTouchShortcut1() const {
	return settings.value("settings/dpad_touch_shortcut1", 9).toUInt();
}
void Settings::SetDpadTouchShortcut1(uint button) {
	settings.setValue("settings/dpad_touch_shortcut1", button);
}

uint Settings::GetDpadTouchShortcut2() const {
	return settings.value("settings/dpad_touch_shortcut2", 10).toUInt();
}
void Settings::SetDpadTouchShortcut2(uint button) {
	settings.setValue("settings/dpad_touch_shortcut2", button);
}

uint Settings::GetDpadTouchShortcut3() const {
	return settings.value("settings/dpad_touch_shortcut3", 7).toUInt();
}
void Settings::SetDpadTouchShortcut3(uint button) {
	settings.setValue("settings/dpad_touch_shortcut3", button);
}

uint Settings::GetDpadTouchShortcut4() const {
	return settings.value("settings/dpad_touch_shortcut4", 0).toUInt();
}
void Settings::SetDpadTouchShortcut4(uint button) {
	settings.setValue("settings/dpad_touch_shortcut4", button);
}

bool Settings::GetStreamMenuEnabled() const
{
	return settings.value("settings/stream_menu_enabled", true).toBool();
}

void Settings::SetStreamMenuEnabled(bool enabled)
{
	settings.setValue("settings/stream_menu_enabled", enabled);
}

uint Settings::GetStreamMenuShortcut1() const {
	return settings.value("settings/stream_menu_shortcut1", 9).toUInt();
}
void Settings::SetStreamMenuShortcut1(uint button) {
	settings.setValue("settings/stream_menu_shortcut1", button);
}

uint Settings::GetStreamMenuShortcut2() const {
	return settings.value("settings/stream_menu_shortcut2", 10).toUInt();
}
void Settings::SetStreamMenuShortcut2(uint button) {
	settings.setValue("settings/stream_menu_shortcut2", button);
}

uint Settings::GetStreamMenuShortcut3() const {
	return settings.value("settings/stream_menu_shortcut3", 11).toUInt();
}
void Settings::SetStreamMenuShortcut3(uint button) {
	settings.setValue("settings/stream_menu_shortcut3", button);
}

uint Settings::GetStreamMenuShortcut4() const {
	return settings.value("settings/stream_menu_shortcut4", 12).toUInt();
}
void Settings::SetStreamMenuShortcut4(uint button) {
	settings.setValue("settings/stream_menu_shortcut4", button);
}

QString Settings::GetPsnAccountId() const
{
	return settings.value("settings/psn_account_id").toString();
}

void Settings::SetPsnAccountId(QString account_id)
{
	settings.setValue("settings/psn_account_id", account_id);
}

ChiakiConnectVideoProfile Settings::GetVideoProfileLocalPS4()
{
	ChiakiConnectVideoProfile profile = {};
	chiaki_connect_video_profile_preset(&profile, GetResolutionLocalPS4(), GetFPSLocalPS4());
	unsigned int bitrate = GetBitrateLocalPS4();
	if(bitrate)
		profile.bitrate = bitrate;
	profile.codec = GetCodecPS4();
	return profile;
}

ChiakiConnectVideoProfile Settings::GetVideoProfileRemotePS4()
{
	ChiakiConnectVideoProfile profile = {};
	chiaki_connect_video_profile_preset(&profile, GetResolutionRemotePS4(), GetFPSRemotePS4());
	unsigned int bitrate = GetBitrateRemotePS4();
	if(bitrate)
		profile.bitrate = bitrate;
	profile.codec = GetCodecPS4();
	return profile;
}

ChiakiConnectVideoProfile Settings::GetVideoProfileLocalPS5()
{
	ChiakiConnectVideoProfile profile = {};
	chiaki_connect_video_profile_preset(&profile, GetResolutionLocalPS5(), GetFPSLocalPS5());
	unsigned int bitrate = GetBitrateLocalPS5();
	if(bitrate)
		profile.bitrate = bitrate;
	profile.codec = GetCodecLocalPS5();
	return profile;
}

ChiakiConnectVideoProfile Settings::GetVideoProfileRemotePS5()
{
	ChiakiConnectVideoProfile profile = {};
	chiaki_connect_video_profile_preset(&profile, GetResolutionRemotePS5(), GetFPSRemotePS5());
	unsigned int bitrate = GetBitrateRemotePS5();
	if(bitrate)
		profile.bitrate = bitrate;
	profile.codec = GetCodecRemotePS5();
	return profile;
}

static const QMap<DisconnectAction, QString> disconnect_action_values = {
	{ DisconnectAction::Ask, "ask" },
	{ DisconnectAction::AlwaysNothing, "nothing" },
	{ DisconnectAction::AlwaysSleep, "sleep" }
};

static const DisconnectAction disconnect_action_default = DisconnectAction::Ask;

DisconnectAction Settings::GetDisconnectAction()
{
	auto v = settings.value("settings/disconnect_action", disconnect_action_values[disconnect_action_default]).toString();
	return disconnect_action_values.key(v, disconnect_action_default);
}

void Settings::SetDisconnectAction(DisconnectAction action)
{
	settings.setValue("settings/disconnect_action", disconnect_action_values[action]);
}

static const QMap<SuspendAction, QString> suspend_action_values = {
	{ SuspendAction::Sleep, "sleep" },
	{ SuspendAction::Nothing, "nothing" },
};

static const SuspendAction suspend_action_default = SuspendAction::Nothing;

SuspendAction Settings::GetSuspendAction()
{
	auto v = settings.value("settings/suspend_action", suspend_action_values[suspend_action_default]).toString();
	return suspend_action_values.key(v, suspend_action_default);
}

void Settings::SetSuspendAction(SuspendAction action)
{
	settings.setValue("settings/suspend_action", suspend_action_values[action]);
}

int Settings::GetDisplayTargetContrast() const
{
	return settings.value("settings/display_target_contrast", 0).toInt();
}

void Settings::SetDisplayTargetContrast(int contrast)
{
	settings.setValue("settings/display_target_contrast", contrast);
}

int Settings::GetDisplayTargetPeak() const
{
	return settings.value("settings/display_target_peak", 0).toInt();
}

void Settings::SetDisplayTargetPeak(int peak)
{
	settings.setValue("settings/display_target_peak", peak);
}

int Settings::GetDisplayTargetTrc() const
{
	return settings.value("settings/display_target_trc", 0).toInt();
}

void Settings::SetDisplayTargetTrc(int trc)
{
	settings.setValue("settings/display_target_trc", trc);
}

int Settings::GetDisplayTargetPrim() const
{
	return settings.value("settings/display_target_prim", 0).toInt();
}

void Settings::SetDisplayTargetPrim(int prim)
{
	settings.setValue("settings/display_target_prim", prim);
}


static const QMap<PlaceboUpscaler, QString> placebo_upscaler_values = {
	{ PlaceboUpscaler::None, "none" },
	{ PlaceboUpscaler::Nearest, "nearest" },
	{ PlaceboUpscaler::Bilinear, "bilinear" },
	{ PlaceboUpscaler::Oversample, "oversample" },
	{ PlaceboUpscaler::Bicubic, "bicubic" },
	{ PlaceboUpscaler::Gaussian, "gaussian" },
	{ PlaceboUpscaler::CatmullRom, "catmull_rom" },
	{ PlaceboUpscaler::Lanczos, "lanczos" },
	{ PlaceboUpscaler::EwaLanczos, "ewa_lanczos" },
	{ PlaceboUpscaler::EwaLanczosSharp, "ewa_lanczossharp" },
	{ PlaceboUpscaler::EwaLanczos4Sharpest, "ewa_lanczos4sharpest" },
	{ PlaceboUpscaler::FSR, "fsr" },
	{ PlaceboUpscaler::FSRCNNX8, "fsrcnnx_x2_8_0_4_1" },
	{ PlaceboUpscaler::FSRCNNX16, "fsrcnnx_x2_16_0_4_1" },
};

static const PlaceboUpscaler placebo_upscaler_default = PlaceboUpscaler::EwaLanczosSharp;

PlaceboUpscaler Settings::GetPlaceboUpscaler() const
{
	auto v = placebo_settings.value("placebo_settings/upscaler", placebo_upscaler_values[placebo_upscaler_default]).toString();
	return placebo_upscaler_values.key(v, placebo_upscaler_default);
}

void Settings::SetPlaceboUpscaler(PlaceboUpscaler upscaler)
{
	placebo_settings.setValue("placebo_settings/upscaler", placebo_upscaler_values[upscaler]);
}

static const PlaceboUpscaler placebo_plane_upscaler_default = PlaceboUpscaler::None;

PlaceboUpscaler Settings::GetPlaceboPlaneUpscaler() const
{
	auto v = placebo_settings.value("placebo_settings/plane_upscaler", placebo_upscaler_values[placebo_plane_upscaler_default]).toString();
	return placebo_upscaler_values.key(v, placebo_plane_upscaler_default);
}

void Settings::SetPlaceboPlaneUpscaler(PlaceboUpscaler upscaler)
{
	placebo_settings.setValue("placebo_settings/plane_upscaler", placebo_upscaler_values[upscaler]);
}

static const QMap<PlaceboDownscaler, QString> placebo_downscaler_values = {
	{ PlaceboDownscaler::None, "none" },
	{ PlaceboDownscaler::Box, "box" },
	{ PlaceboDownscaler::Hermite, "hermite" },
	{ PlaceboDownscaler::Bilinear, "bilinear" },
	{ PlaceboDownscaler::Bicubic, "bicubic" },
	{ PlaceboDownscaler::Gaussian, "gaussian" },
	{ PlaceboDownscaler::CatmullRom, "catmull_rom" },
	{ PlaceboDownscaler::Mitchell, "mitchell" },
	{ PlaceboDownscaler::Lanczos, "lanczos" },
};

static const PlaceboDownscaler placebo_downscaler_default = PlaceboDownscaler::Hermite;

PlaceboDownscaler Settings::GetPlaceboDownscaler() const
{
	auto v = placebo_settings.value("placebo_settings/downscaler", placebo_downscaler_values[placebo_downscaler_default]).toString();
	return placebo_downscaler_values.key(v, placebo_downscaler_default);
}

void Settings::SetPlaceboDownscaler(PlaceboDownscaler downscaler)
{
	placebo_settings.setValue("placebo_settings/downscaler", placebo_downscaler_values[downscaler]);
}

static const PlaceboDownscaler placebo_plane_downscaler_default = PlaceboDownscaler::None;

PlaceboDownscaler Settings::GetPlaceboPlaneDownscaler() const
{
	auto v = placebo_settings.value("placebo_settings/plane_downscaler", placebo_downscaler_values[placebo_plane_downscaler_default]).toString();
	return placebo_downscaler_values.key(v, placebo_plane_downscaler_default);
}

void Settings::SetPlaceboPlaneDownscaler(PlaceboDownscaler downscaler)
{
	placebo_settings.setValue("placebo_settings/plane_downscaler", placebo_downscaler_values[downscaler]);
}

PlaceboFrameMixer Settings::GetPlaceboFrameMixer() const
{
	auto v = settings.value(frame_mixer_key, placebo_frame_mixer_values[placebo_frame_mixer_default]).toString().toLower();
	return placebo_frame_mixer_lookup.value(v, placebo_frame_mixer_default);
}

void Settings::SetPlaceboFrameMixer(PlaceboFrameMixer frame_mixer)
{
	settings.setValue(frame_mixer_key, placebo_frame_mixer_values[frame_mixer]);
}

bool Settings::GetPlaceboDeinterlaceEnabled() const
{
	QString value = placebo_settings.value("placebo_settings/deinterlace", "no").toString().toLower();
	return value == "yes";
}

void Settings::SetPlaceboDeinterlaceEnabled(bool enabled)
{
	placebo_settings.setValue("placebo_settings/deinterlace", enabled ? "yes" : "no");
}

PlaceboDeinterlacePreset Settings::GetPlaceboDeinterlacePreset() const
{
	auto v = placebo_settings.value("placebo_settings/deinterlace_preset", placebo_deinterlace_preset_values[placebo_deinterlace_preset_default]).toString();
	return placebo_deinterlace_preset_lookup.value(v, placebo_deinterlace_preset_default);
}

void Settings::SetPlaceboDeinterlacePreset(PlaceboDeinterlacePreset preset)
{
	placebo_settings.setValue("placebo_settings/deinterlace_preset", placebo_deinterlace_preset_values[preset]);
}

PlaceboDeinterlaceAlgorithm Settings::GetPlaceboDeinterlaceAlgorithm() const
{
	auto v = placebo_settings.value("placebo_settings/deinterlace_algo", placebo_deinterlace_algo_values[placebo_deinterlace_algo_default]).toString();
	return placebo_deinterlace_algo_lookup.value(v, placebo_deinterlace_algo_default);
}

void Settings::SetPlaceboDeinterlaceAlgorithm(PlaceboDeinterlaceAlgorithm algorithm)
{
	placebo_settings.setValue("placebo_settings/deinterlace_algo", placebo_deinterlace_algo_values[algorithm]);
}

bool Settings::GetPlaceboDeinterlaceSkipSpatial() const
{
	QString value = placebo_settings.value("placebo_settings/deinterlace_skip_spatial", "no").toString().toLower();
	return value == "yes";
}

void Settings::SetPlaceboDeinterlaceSkipSpatial(bool skip)
{
	placebo_settings.setValue("placebo_settings/deinterlace_skip_spatial", skip ? "yes" : "no");
}

QString Settings::GetPlaceboDeinterlacePresetValue() const
{
	return placebo_settings.value("placebo_settings/deinterlace_preset", placebo_deinterlace_preset_values[placebo_deinterlace_preset_default]).toString();
}

QString Settings::GetPlaceboDeinterlaceAlgorithmValue() const
{
	return placebo_settings.value("placebo_settings/deinterlace_algo", placebo_deinterlace_algo_values[placebo_deinterlace_algo_default]).toString();
}

float Settings::GetPlaceboAntiringingStrength() const
{
	return placebo_settings.value("placebo_settings/antiringing_strength", 0.0).toFloat();
}

void Settings::SetPlaceboAntiringingStrength(float strength)
{
	placebo_settings.setValue("placebo_settings/antiringing_strength", QString("%1").arg(strength, 0, 'f', 2));
}

bool Settings::GetPlaceboDebandEnabled() const
{
	QString value = placebo_settings.value("placebo_settings/deband", "yes").toString();
	bool enabled;
	if(value == "yes")
		enabled = true;
	else
		enabled = false;
	return enabled;
}

void Settings::SetPlaceboDebandEnabled(bool enabled)
{
	placebo_settings.setValue("placebo_settings/deband", enabled ? "yes" : "no");
}

static const QMap<PlaceboDebandPreset, QString> placebo_deband_preset_values = {
	{ PlaceboDebandPreset::None, "" },
	{ PlaceboDebandPreset::Default, "default" },
};

static const PlaceboDebandPreset placebo_deband_preset_default = PlaceboDebandPreset::None;

PlaceboDebandPreset Settings::GetPlaceboDebandPreset() const
{
	auto v = placebo_settings.value("placebo_settings/deband_preset", placebo_deband_preset_values[placebo_deband_preset_default]).toString();
	return placebo_deband_preset_values.key(v, placebo_deband_preset_default);
}

void Settings::SetPlaceboDebandPreset(PlaceboDebandPreset preset)
{
	if(placebo_deband_preset_values[preset].isEmpty())
		placebo_settings.remove("placebo_settings/deband_preset");
	else
		placebo_settings.setValue("placebo_settings/deband_preset", placebo_deband_preset_values[preset]);
}

int Settings::GetPlaceboDebandIterations() const
{
	return placebo_settings.value("placebo_settings/deband_iterations", 1).toInt();
}

void Settings::SetPlaceboDebandIterations(int iterations)
{
	placebo_settings.setValue("placebo_settings/deband_iterations", iterations);
}

float Settings::GetPlaceboDebandThreshold() const
{
	return placebo_settings.value("placebo_settings/deband_threshold", 3.0).toFloat();
}

void Settings::SetPlaceboDebandThreshold(float threshold)
{
	placebo_settings.setValue("placebo_settings/deband_threshold",QString("%1").arg(threshold, 0, 'f', 1));
}

float Settings::GetPlaceboDebandRadius() const
{
	return placebo_settings.value("placebo_settings/deband_radius", 16.0).toFloat();
}

void Settings::SetPlaceboDebandRadius(float radius)
{
	placebo_settings.setValue("placebo_settings/deband_radius", QString("%1").arg(radius, 0, 'f', 1));
}

float Settings::GetPlaceboDebandGrain() const
{
	return placebo_settings.value("placebo_settings/deband_grain", 4.0).toFloat();
}

void Settings::SetPlaceboDebandGrain(float grain)
{
	placebo_settings.setValue("placebo_settings/deband_grain", QString("%1").arg(grain, 0, 'f', 1));
}

bool Settings::GetPlaceboSigmoidEnabled() const
{
	QString value = placebo_settings.value("placebo_settings/sigmoid", "yes").toString();
	bool enabled;
	if(value == "yes")
		enabled = true;
	else
		enabled = false;
	return enabled;
}

void Settings::SetPlaceboSigmoidEnabled(bool enabled)
{
	if(enabled)
		placebo_settings.setValue("placebo_settings/sigmoid", "yes");
	else
		placebo_settings.setValue("placebo_settings/sigmoid", "no");
}

static const QMap<PlaceboSigmoidPreset, QString> placebo_sigmoid_preset_values = {
	{ PlaceboSigmoidPreset::None, "" },
	{ PlaceboSigmoidPreset::Default, "default" },
};

static const PlaceboSigmoidPreset placebo_sigmoid_preset_default = PlaceboSigmoidPreset::None;

PlaceboSigmoidPreset Settings::GetPlaceboSigmoidPreset() const
{
	auto v = placebo_settings.value("placebo_settings/sigmoid_preset", placebo_sigmoid_preset_values[placebo_sigmoid_preset_default]).toString();
	return placebo_sigmoid_preset_values.key(v, placebo_sigmoid_preset_default);
}

void Settings::SetPlaceboSigmoidPreset(PlaceboSigmoidPreset preset)
{
	if(placebo_sigmoid_preset_values[preset].isEmpty())
		placebo_settings.remove("placebo_settings/sigmoid_preset");
	else
		placebo_settings.setValue("placebo_settings/sigmoid_preset", placebo_sigmoid_preset_values[preset]);
}

float Settings::GetPlaceboSigmoidCenter() const
{
	return placebo_settings.value("placebo_settings/sigmoid_center", 0.75).toFloat();
}

void Settings::SetPlaceboSigmoidCenter(float center)
{
	placebo_settings.setValue("placebo_settings/sigmoid_center", QString("%1").arg(center, 0, 'f', 2));
}

float Settings::GetPlaceboSigmoidSlope() const
{
	return placebo_settings.value("placebo_settings/sigmoid_slope", 6.5).toFloat();
}

void Settings::SetPlaceboSigmoidSlope(float slope)
{
	placebo_settings.setValue("placebo_settings/sigmoid_slope", QString("%1").arg(slope, 0, 'f', 1));
}

bool Settings::GetPlaceboColorAdjustmentEnabled() const
{
	QString value = placebo_settings.value("placebo_settings/color_adjustment", "yes").toString();
	bool enabled;
	if(value == "yes")
		enabled = true;
	else
		enabled = false;
	return enabled;
}

void Settings::SetPlaceboColorAdjustmentEnabled(bool enabled)
{
	if(enabled)
		placebo_settings.setValue("placebo_settings/color_adjustment", "yes");
	else
		placebo_settings.setValue("placebo_settings/color_adjustment", "no");
}

static const QMap<PlaceboColorAdjustmentPreset, QString> placebo_color_adjustment_preset_values = {
	{ PlaceboColorAdjustmentPreset::None, "" },
	{ PlaceboColorAdjustmentPreset::Neutral, "neutral" },
};

static const PlaceboColorAdjustmentPreset placebo_color_adjustment_preset_default = PlaceboColorAdjustmentPreset::None;

PlaceboColorAdjustmentPreset Settings::GetPlaceboColorAdjustmentPreset() const
{
	auto v = placebo_settings.value("placebo_settings/color_adjustment_preset", placebo_color_adjustment_preset_values[placebo_color_adjustment_preset_default]).toString();
	return placebo_color_adjustment_preset_values.key(v, placebo_color_adjustment_preset_default);
}

void Settings::SetPlaceboColorAdjustmentPreset(PlaceboColorAdjustmentPreset preset)
{
	if(placebo_color_adjustment_preset_values[preset].isEmpty())
		placebo_settings.remove("placebo_settings/color_adjustment_preset");
	else
		placebo_settings.setValue("placebo_settings/color_adjustment_preset", placebo_color_adjustment_preset_values[preset]);
}

float Settings::GetPlaceboColorAdjustmentBrightness() const
{
	return placebo_settings.value("placebo_settings/brightness", 0.0).toFloat();
}

void Settings::SetPlaceboColorAdjustmentBrightness(float brightness)
{
	placebo_settings.setValue("placebo_settings/brightness", QString("%1").arg(brightness, 0, 'f', 2));
}

float Settings::GetPlaceboColorAdjustmentContrast() const
{
	return placebo_settings.value("placebo_settings/contrast", 1.0).toFloat();
}

void Settings::SetPlaceboColorAdjustmentContrast(float contrast)
{
	placebo_settings.setValue("placebo_settings/contrast", QString("%1").arg(contrast, 0, 'f', 1));
}

float Settings::GetPlaceboColorAdjustmentSaturation() const
{
	return placebo_settings.value("placebo_settings/saturation", 1.0).toFloat();
}

void Settings::SetPlaceboColorAdjustmentSaturation(float saturation)
{
	placebo_settings.setValue("placebo_settings/saturation", QString("%1").arg(saturation, 0, 'f', 2));
}

float Settings::GetPlaceboColorAdjustmentHue() const
{
	return placebo_settings.value("placebo_settings/hue", 0.0).toFloat();
}

void Settings::SetPlaceboColorAdjustmentHue(float hue)
{
	placebo_settings.setValue("placebo_settings/hue", QString("%1").arg(hue, 0, 'f', 2));
}

float Settings::GetPlaceboColorAdjustmentGamma() const
{
	return placebo_settings.value("placebo_settings/gamma", 1.0).toFloat();
}

void Settings::SetPlaceboColorAdjustmentGamma(float gamma)
{
	placebo_settings.setValue("placebo_settings/gamma", QString("%1").arg(gamma, 0, 'f', 1));
}

float Settings::GetPlaceboColorAdjustmentTemperature() const
{
	return placebo_settings.value("placebo_settings/temperature", 0.0).toFloat();
}

void Settings::SetPlaceboColorAdjustmentTemperature(float temperature)
{
	placebo_settings.setValue("placebo_settings/temperature", QString("%1").arg(temperature, 0, 'f', 3));
}

bool Settings::GetPlaceboPeakDetectionEnabled() const
{
	QString value = placebo_settings.value("placebo_settings/peak_detect", "yes").toString();
	bool enabled;
	if(value == "yes")
		enabled = true;
	else
		enabled = false;
	return enabled;
}

void Settings::SetPlaceboPeakDetectionEnabled(bool enabled)
{
	if(enabled)
		placebo_settings.setValue("placebo_settings/peak_detect", "yes");
	else
		placebo_settings.setValue("placebo_settings/peak_detect", "no");
}

static const QMap<PlaceboPeakDetectionPreset, QString> placebo_peak_detection_preset_values = {
	{ PlaceboPeakDetectionPreset::None, "" },
	{ PlaceboPeakDetectionPreset::Default, "default" },
	{ PlaceboPeakDetectionPreset::HighQuality, "high_quality" },
};

static const PlaceboPeakDetectionPreset placebo_peak_detection_preset_default = PlaceboPeakDetectionPreset::None;

PlaceboPeakDetectionPreset Settings::GetPlaceboPeakDetectionPreset() const
{
	auto v = placebo_settings.value("placebo_settings/peak_detect_preset", placebo_peak_detection_preset_values[placebo_peak_detection_preset_default]).toString();
	return placebo_peak_detection_preset_values.key(v, placebo_peak_detection_preset_default);
}

void Settings::SetPlaceboPeakDetectionPreset(PlaceboPeakDetectionPreset preset)
{
	if(placebo_peak_detection_preset_values[preset].isEmpty())
		placebo_settings.remove("placebo_settings/peak_detect_preset");
	else
		placebo_settings.setValue("placebo_settings/peak_detect_preset", placebo_peak_detection_preset_values[preset]);
}

float Settings::GetPlaceboPeakDetectionPeakSmoothingPeriod() const
{
	return placebo_settings.value("placebo_settings/peak_smoothing_period", 20.0).toFloat();
}

void Settings::SetPlaceboPeakDetectionPeakSmoothingPeriod(float period)
{
	placebo_settings.setValue("placebo_settings/peak_smoothing_period", QString("%1").arg(period, 0, 'f', 1));
}

float Settings::GetPlaceboPeakDetectionSceneThresholdLow() const
{
	return placebo_settings.value("placebo_settings/scene_threshold_low", 1.0).toFloat();
}

void Settings::SetPlaceboPeakDetectionSceneThresholdLow(float threshold_low)
{
	placebo_settings.setValue("placebo_settings/scene_threshold_low", QString("%1").arg(threshold_low, 0, 'f', 1));
}

float Settings::GetPlaceboPeakDetectionSceneThresholdHigh() const
{
	return placebo_settings.value("placebo_settings/scene_threshold_high", 3.0).toFloat();
}

void Settings::SetPlaceboPeakDetectionSceneThresholdHigh(float threshold_high)
{
	placebo_settings.setValue("placebo_settings/scene_threshold_high", QString("%1").arg(threshold_high, 0, 'f', 1));
}

float Settings::GetPlaceboPeakDetectionPeakPercentile() const
{
	return placebo_settings.value("placebo_settings/peak_percentile", 100.0).toFloat();
}

void Settings::SetPlaceboPeakDetectionPeakPercentile(float peak)
{
	placebo_settings.setValue("placebo_settings/peak_percentile", QString("%1").arg(peak, 0, 'f', 3));
}

float Settings::GetPlaceboPeakDetectionBlackCutoff() const
{
	return placebo_settings.value("placebo_settings/black_cutoff", 1.0).toFloat();
}

void Settings::SetPlaceboPeakDetectionBlackCutoff(float cutoff)
{
	placebo_settings.setValue("placebo_settings/black_cutoff", QString("%1").arg(cutoff, 0, 'f', 1));
}

bool Settings::GetPlaceboPeakDetectionAllowDelayedPeak() const
{
	bool allowed;
	QString value = placebo_settings.value("placebo_settings/allow_delayed_peak", "no").toString();
	if(value == "yes")
		allowed = true;
	else
		allowed = false;
	return allowed;
}

void Settings::SetPlaceboPeakDetectionAllowDelayedPeak(bool allowed)
{
	if(allowed)
		placebo_settings.setValue("placebo_settings/allow_delayed_peak", "yes");
	else
		placebo_settings.setValue("placebo_settings/allow_delayed_peak", "no");
}

bool Settings::GetPlaceboColorMappingEnabled() const
{
	bool enabled;
	QString value = placebo_settings.value("placebo_settings/color_map", "yes").toString();
	if(value == "yes")
		enabled = true;
	else
		enabled = false;
	return enabled;
}

void Settings::SetPlaceboColorMappingEnabled(bool enabled)
{
	if(enabled)
		placebo_settings.setValue("placebo_settings/color_map", "yes");
	else
		placebo_settings.setValue("placebo_settings/color_map", "no");
}

static const QMap<PlaceboColorMappingPreset, QString> placebo_color_mapping_preset_values = {
	{ PlaceboColorMappingPreset::None, "" },
	{ PlaceboColorMappingPreset::Default, "default" },
	{ PlaceboColorMappingPreset::HighQuality, "high_quality" },
};

static const PlaceboColorMappingPreset placebo_color_mapping_default = PlaceboColorMappingPreset::None;

PlaceboColorMappingPreset Settings::GetPlaceboColorMappingPreset() const
{
	auto v = placebo_settings.value("placebo_settings/color_map_preset", placebo_color_mapping_preset_values[placebo_color_mapping_default]).toString();
	return placebo_color_mapping_preset_values.key(v, placebo_color_mapping_default);
}

void Settings::SetPlaceboColorMappingPreset(PlaceboColorMappingPreset preset)
{
	if(placebo_color_mapping_preset_values[preset].isEmpty())
		placebo_settings.remove("placebo_settings/color_map_preset");
	else
		placebo_settings.setValue("placebo_settings/color_map_preset", placebo_color_mapping_preset_values[preset]);
}

static const QMap<PlaceboGamutMappingFunction, QString> placebo_gamut_mapping_function_values = {
	{ PlaceboGamutMappingFunction::Clip, "clip" },
	{ PlaceboGamutMappingFunction::Perceptual, "perceptual" },
	{ PlaceboGamutMappingFunction::SoftClip, "softclip" },
	{ PlaceboGamutMappingFunction::Relative, "relative" },
	{ PlaceboGamutMappingFunction::Saturation, "saturation" },
	{ PlaceboGamutMappingFunction::Absolute, "absolute" },
	{ PlaceboGamutMappingFunction::Desaturate, "desaturate" },
	{ PlaceboGamutMappingFunction::Darken, "darken" },
	{ PlaceboGamutMappingFunction::Highlight, "highlight" },
	{ PlaceboGamutMappingFunction::Linear, "linear" },
};

static const PlaceboGamutMappingFunction placebo_gamut_mapping_function_default = PlaceboGamutMappingFunction::Perceptual;

PlaceboGamutMappingFunction Settings::GetPlaceboGamutMappingFunction() const
{
	auto v = placebo_settings.value("placebo_settings/gamut_mapping", placebo_gamut_mapping_function_values[placebo_gamut_mapping_function_default]).toString();
	return placebo_gamut_mapping_function_values.key(v, placebo_gamut_mapping_function_default);
}

void Settings::SetPlaceboGamutMappingFunction(PlaceboGamutMappingFunction function)
{
	placebo_settings.setValue("placebo_settings/gamut_mapping", placebo_gamut_mapping_function_values[function]);
}

float Settings::GetPlaceboGamutMappingPerceptualDeadzone() const
{
	return placebo_settings.value("placebo_settings/perceptual_deadzone", 0.30).toFloat();
}

void Settings::SetPlaceboGamutMappingPerceptualDeadzone(float deadzone)
{
	placebo_settings.setValue("placebo_settings/perceptual_deadzone", QString("%1").arg(deadzone, 0, 'f', 2));
}

float Settings::GetPlaceboGamutMappingPerceptualStrength() const
{
	return placebo_settings.value("placebo_settings/perceptual_strength", 0.80).toFloat();
}

void Settings::SetPlaceboGamutMappingPerceptualStrength(float strength)
{
	placebo_settings.setValue("placebo_settings/perceptual_strength", QString("%1").arg(strength, 0, 'f', 2));
}

float Settings::GetPlaceboGamutMappingColorimetricGamma() const
{
	return placebo_settings.value("placebo_settings/colorimetric_gamma", 1.80).toFloat();
}

void Settings::SetPlaceboGamutMappingColorimetricGamma(float gamma)
{
	placebo_settings.setValue("placebo_settings/colorimetric_gamma", QString("%1").arg(gamma, 0, 'f', 2));
}

float Settings::GetPlaceboGamutMappingSoftClipKnee() const
{
	return placebo_settings.value("placebo_settings/softclip_knee", 0.70).toFloat();
}

void Settings::SetPlaceboGamutMappingSoftClipKnee(float knee)
{
	placebo_settings.setValue("placebo_settings/softclip_knee", QString("%1").arg(knee, 0, 'f', 2));
}

float Settings::GetPlaceboGamutMappingSoftClipDesat() const
{
	return placebo_settings.value("placebo_settings/softclip_desat", 0.35).toFloat();
}

void Settings::SetPlaceboGamutMappingSoftClipDesat(float strength)
{
	placebo_settings.setValue("placebo_settings/softclip_desat", QString("%1").arg(strength, 0, 'f', 2));
}

int Settings::GetPlaceboGamutMappingLut3dSizeI() const
{
	return placebo_settings.value("placebo_settings/lut3d_size_I", 48).toInt();
}

void Settings::SetPlaceboGamutMappingLut3dSizeI(int size)
{
	placebo_settings.setValue("placebo_settings/lut3d_size_I", size);
}

int Settings::GetPlaceboGamutMappingLut3dSizeC() const
{
	return placebo_settings.value("placebo_settings/lut3d_size_C", 32).toInt();
}

void Settings::SetPlaceboGamutMappingLut3dSizeC(int size)
{
	placebo_settings.setValue("placebo_settings/lut3d_size_C", size);
}

int Settings::GetPlaceboGamutMappingLut3dSizeH() const
{
	return placebo_settings.value("placebo_settings/lut3d_size_h", 256).toInt();
}

void Settings::SetPlaceboGamutMappingLut3dSizeH(int size)
{
	placebo_settings.setValue("placebo_settings/lut3d_size_h", size);
}

bool Settings::GetPlaceboGamutMappingLut3dTricubicEnabled() const
{
	QString value = placebo_settings.value("placebo_settings/lut3d_tricubic", "no").toString();
	bool enabled;
	if(value == "yes")
		enabled = true;
	else
		enabled = false;
	return enabled;
}

void Settings::SetPlaceboGamutMappingLut3dTricubicEnabled(bool enabled)
{
	if(enabled)
		placebo_settings.setValue("placebo_settings/lut3d_tricubic", "yes");
	else
		placebo_settings.setValue("placebo_settings/lut3d_tricubic", "no");
}

bool Settings::GetPlaceboGamutMappingGamutExpansionEnabled() const
{
	QString value = placebo_settings.value("placebo_settings/gamut_expansion", "no").toString();
	bool enabled;
	if(value == "yes")
		enabled = true;
	else
		enabled = false;
	return enabled;
}

void Settings::SetPlaceboGamutMappingGamutExpansionEnabled(bool enabled)
{
	if(enabled)
		placebo_settings.setValue("placebo_settings/gamut_expansion", "yes");
	else
		placebo_settings.setValue("placebo_settings/gamut_expansion", "no");
}

static const QMap<PlaceboToneMappingFunction, QString> placebo_tone_mapping_function_values = {
	{ PlaceboToneMappingFunction::Clip, "clip" },
	{ PlaceboToneMappingFunction::Spline, "spline" },
	{ PlaceboToneMappingFunction::St209440, "st2094-40" },
	{ PlaceboToneMappingFunction::St209410, "st2094-10" },
	{ PlaceboToneMappingFunction::Bt2390, "bt2390" },
	{ PlaceboToneMappingFunction::Bt2446a, "bt2446a" },
	{ PlaceboToneMappingFunction::Reinhard, "reinhard" },
	{ PlaceboToneMappingFunction::Mobius, "mobius" },
	{ PlaceboToneMappingFunction::Hable, "hable" },
	{ PlaceboToneMappingFunction::Gamma, "gamma" },
	{ PlaceboToneMappingFunction::Linear, "linear" },
	{ PlaceboToneMappingFunction::LinearLight, "linearlight" },
};

static const PlaceboToneMappingFunction placebo_tone_mapping_function_default = PlaceboToneMappingFunction::Spline;

PlaceboToneMappingFunction Settings::GetPlaceboToneMappingFunction() const
{
	auto v = placebo_settings.value("placebo_settings/tone_mapping", placebo_tone_mapping_function_values[placebo_tone_mapping_function_default]).toString();
	return placebo_tone_mapping_function_values.key(v, placebo_tone_mapping_function_default);
}

void Settings::SetPlaceboToneMappingFunction(PlaceboToneMappingFunction function)
{
	placebo_settings.setValue("placebo_settings/tone_mapping", placebo_tone_mapping_function_values[function]);
}

float Settings::GetPlaceboToneMappingKneeAdaptation() const
{
	return placebo_settings.value("placebo_settings/knee_adaptation", 0.4).toFloat();
}

void Settings::SetPlaceboToneMappingKneeAdaptation(float knee)
{
	placebo_settings.setValue("placebo_settings/knee_adaptation", QString("%1").arg(knee, 0, 'f', 2));
}

float Settings::GetPlaceboToneMappingKneeMinimum() const
{
	return placebo_settings.value("placebo_settings/knee_minimum", 0.1).toFloat();
}

void Settings::SetPlaceboToneMappingKneeMinimum(float knee)
{
	placebo_settings.setValue("placebo_settings/knee_minimum", QString("%1").arg(knee, 0, 'f', 2));
}

float Settings::GetPlaceboToneMappingKneeMaximum() const
{
	return placebo_settings.value("placebo_settings/knee_maximum", 0.8).toFloat();
}

void Settings::SetPlaceboToneMappingKneeMaximum(float knee)
{
	placebo_settings.setValue("placebo_settings/knee_maximum", QString("%1").arg(knee, 0, 'f', 2));
}

float Settings::GetPlaceboToneMappingKneeDefault() const
{
	return placebo_settings.value("placebo_settings/knee_default", 0.4).toFloat();
}

void Settings::SetPlaceboToneMappingKneeDefault(float knee)
{
	placebo_settings.setValue("placebo_settings/knee_default", QString("%1").arg(knee, 0, 'f', 2));
}

float Settings::GetPlaceboToneMappingKneeOffset() const
{
	return placebo_settings.value("placebo_settings/knee_offset", 1.0).toFloat();
}

void Settings::SetPlaceboToneMappingKneeOffset(float knee)
{
	placebo_settings.setValue("placebo_settings/knee_offset", QString("%1").arg(knee, 0, 'f', 2));
}

float Settings::GetPlaceboToneMappingSlopeTuning() const
{
	return placebo_settings.value("placebo_settings/slope_tuning", 1.5).toFloat();
}

void Settings::SetPlaceboToneMappingSlopeTuning(float slope)
{
	placebo_settings.setValue("placebo_settings/slope_tuning", QString("%1").arg(slope, 0, 'f', 1));
}

float Settings::GetPlaceboToneMappingSlopeOffset() const
{
	return placebo_settings.value("placebo_settings/slope_offset", 0.2).toFloat();
}

void Settings::SetPlaceboToneMappingSlopeOffset(float offset)
{
	placebo_settings.setValue("placebo_settings/slope_offset", QString("%1").arg(offset, 0, 'f', 2));
}

float Settings::GetPlaceboToneMappingSplineContrast() const
{
	return placebo_settings.value("placebo_settings/spline_contrast", 0.5).toFloat();
}

void Settings::SetPlaceboToneMappingSplineContrast(float contrast)
{
	placebo_settings.setValue("placebo_settings/spline_contrast", QString("%1").arg(contrast, 0, 'f', 2));
}

float Settings::GetPlaceboToneMappingReinhardContrast() const
{
	return placebo_settings.value("placebo_settings/reinhard_contrast", 0.5).toFloat();
}

void Settings::SetPlaceboToneMappingReinhardContrast(float contrast)
{
	placebo_settings.setValue("placebo_settings/reinhard_contrast", QString("%1").arg(contrast, 0, 'f', 2));
}

float Settings::GetPlaceboToneMappingLinearKnee() const
{
	return placebo_settings.value("placebo_settings/linear_knee", 0.3).toFloat();
}

void Settings::SetPlaceboToneMappingLinearKnee(float knee)
{
	placebo_settings.setValue("placebo_settings/linear_knee", QString("%1").arg(knee, 0, 'f', 2));
}

float Settings::GetPlaceboToneMappingExposure() const
{
	return placebo_settings.value("placebo_settings/exposure", 1.0).toFloat();
}

void Settings::SetPlaceboToneMappingExposure(float exposure)
{
	placebo_settings.setValue("placebo_settings/exposure", QString("%1").arg(exposure, 0, 'f', 1));
}

bool Settings::GetPlaceboToneMappingInverseToneMappingEnabled() const
{
	QString value = placebo_settings.value("placebo_settings/inverse_tone_mapping", "no").toString();
	bool enabled;
	if(value == "yes")
		enabled = true;
	else
		enabled = false;
	return enabled;
}

void Settings::SetPlaceboToneMappingInverseToneMappingEnabled(bool enabled)
{
	if(enabled)
		placebo_settings.setValue("placebo_settings/inverse_tone_mapping", "yes");
	else
		placebo_settings.setValue("placebo_settings/inverse_tone_mapping", "no");
}

static const QMap<PlaceboToneMappingMetadata, QString> placebo_tone_mapping_metadata_values = {
	{ PlaceboToneMappingMetadata::Any, "any" },
	{ PlaceboToneMappingMetadata::None, "none" },
	{ PlaceboToneMappingMetadata::Hdr10, "hdr10" },
	{ PlaceboToneMappingMetadata::Hdr10Plus, "hdr10plus" },
	{ PlaceboToneMappingMetadata::CieY, "cie_y" },
};

static const PlaceboToneMappingMetadata placebo_tone_mapping_metadata_default = PlaceboToneMappingMetadata::Any;

PlaceboToneMappingMetadata Settings::GetPlaceboToneMappingMetadata() const
{
	auto v = placebo_settings.value("placebo_settings/tone_map_metadata", placebo_tone_mapping_metadata_values[placebo_tone_mapping_metadata_default]).toString();
	return placebo_tone_mapping_metadata_values.key(v, placebo_tone_mapping_metadata_default);
}

void Settings::SetPlaceboToneMappingMetadata(PlaceboToneMappingMetadata function)
{
	placebo_settings.setValue("placebo_settings/tone_map_metadata", placebo_tone_mapping_metadata_values[function]);
}

int Settings::GetPlaceboToneMappingToneLutSize() const
{
	return placebo_settings.value("placebo_settings/tone_lut_size", 256).toInt();
}

void Settings::SetPlaceboToneMappingToneLutSize(int size)
{
	placebo_settings.setValue("placebo_settings/tone_lut_size", size);
}

float Settings::GetPlaceboToneMappingContrastRecovery() const
{
	return placebo_settings.value("placebo_settings/contrast_recovery", 0.0).toFloat();
}

void Settings::SetPlaceboToneMappingContrastRecovery(float recovery)
{
	placebo_settings.setValue("placebo_settings/contrast_recovery", QString("%1").arg(recovery, 0, 'f', 2));
}

float Settings::GetPlaceboToneMappingContrastSmoothness() const
{
	return placebo_settings.value("placebo_settings/contrast_smoothness", 3.5).toFloat();
}

void Settings::SetPlaceboToneMappingContrastSmoothness(float smoothness)
{
	placebo_settings.setValue("placebo_settings/contrast_smoothness", QString("%1").arg(smoothness, 0, 'f', 1));
}

void Settings::LoadProfiles()
{
	profiles.clear();
	int count = default_settings.beginReadArray("profiles");
	for(int i = 0; i<count; i++)
	{
		default_settings.setArrayIndex(i);
		profiles.append(default_settings.value("settings/profile_name").toString());
	}
	default_settings.endArray();
}

void Settings::SaveProfiles()
{
	default_settings.beginWriteArray("profiles");
	for(int i = 0; i<profiles.size(); i++)
	{
		default_settings.setArrayIndex(i);
		default_settings.setValue("settings/profile_name", profiles[i]);
	}
	default_settings.endArray();
}

void Settings::DeleteProfile(QString profile)
{
	QSettings delete_profile(QCoreApplication::organizationName(), QStringLiteral("%1-%2").arg(QCoreApplication::applicationName(), profile));
	registered_hosts.clear();
	manual_hosts.clear();
	controller_mappings.clear();
	SaveRegisteredHosts(&delete_profile);
	SaveHiddenHosts(&delete_profile);
	SaveManualHosts(&delete_profile);
	SaveControllerMappings(&delete_profile);
	delete_profile.remove("settings");
	profiles.removeOne(profile);
	SaveProfiles();
	emit ProfilesUpdated();
	LoadRegisteredHosts();
	LoadHiddenHosts();
	LoadManualHosts();
	LoadControllerMappings();
}

void Settings::LoadRegisteredHosts(QSettings *qsettings)
{
	if(!qsettings)
		qsettings = &settings;
	registered_hosts.clear();
	nickname_registered_hosts.clear();
	ps4s_registered = 0;

	int count = qsettings->beginReadArray("registered_hosts");
	for(int i=0; i<count; i++)
	{
		qsettings->setArrayIndex(i);
		RegisteredHost host = RegisteredHost::LoadFromSettings(qsettings);
		registered_hosts[host.GetServerMAC()] = host;
		nickname_registered_hosts[host.GetServerNickname()] = host;
		if(!chiaki_target_is_ps5(host.GetTarget()))
			ps4s_registered++;
	}
	qsettings->endArray();
	emit RegisteredHostsUpdated();
}

void Settings::SaveRegisteredHosts(QSettings *qsettings)
{
	if(!qsettings)
		qsettings = &settings;
	qsettings->beginWriteArray("registered_hosts");
	int i=0;
	for(const auto &host : registered_hosts)
	{
		qsettings->setArrayIndex(i);
		host.SaveToSettings(qsettings);
		i++;
	}
	qsettings->endArray();
}

void Settings::AddRegisteredHost(const RegisteredHost &host)
{
	if(!registered_hosts.contains(host.GetServerMAC()) && !chiaki_target_is_ps5(host.GetTarget()))
		ps4s_registered++;
	registered_hosts[host.GetServerMAC()] = host;
	nickname_registered_hosts[host.GetServerNickname()] = host;
	SaveRegisteredHosts();
	emit RegisteredHostsUpdated();
}

void Settings::RemoveRegisteredHost(const HostMAC &mac)
{
	if(!registered_hosts.contains(mac))
		return;
	const RegisteredHost removed = registered_hosts.take(mac);
	// Also drop the nickname entry (PSN hosts are resolved by nickname) and the PS4 count,
	// otherwise a deleted console still counts as registered until restart.
	const QString nick = removed.GetServerNickname();
	if(nickname_registered_hosts.contains(nick) && nickname_registered_hosts[nick].GetServerMAC() == mac)
		nickname_registered_hosts.remove(nick);
	if(!chiaki_target_is_ps5(removed.GetTarget()) && ps4s_registered > 0)
		ps4s_registered--;
	SaveRegisteredHosts();
	emit RegisteredHostsUpdated();
}

void Settings::LoadHiddenHosts(QSettings *qsettings)
{
	if(!qsettings)
		qsettings = &settings;
	hidden_hosts.clear();
	int count = qsettings->beginReadArray("hidden_hosts");
	for(int i=0; i<count; i++)
	{
		qsettings->setArrayIndex(i);
		HiddenHost host = HiddenHost::LoadFromSettings(qsettings);
		hidden_hosts[host.GetMAC()] = host;
	}
	qsettings->endArray();
	emit HiddenHostsUpdated();
}

void Settings::SaveHiddenHosts(QSettings *qsettings)
{
	if(!qsettings)
		qsettings = &settings;
	qsettings->beginWriteArray("hidden_hosts");
	int i=0;
	for(const auto &host : hidden_hosts)
	{
		qsettings->setArrayIndex(i);
		host.SaveToSettings(qsettings);
		i++;
	}
	qsettings->endArray();
}

void Settings::AddHiddenHost(const HiddenHost &host)
{
	hidden_hosts[host.GetMAC()] = host;
	SaveHiddenHosts();
	emit HiddenHostsUpdated();
}

void Settings::RemoveHiddenHost(const HostMAC &mac)
{
	if(!hidden_hosts.contains(mac))
		return;
	hidden_hosts.remove(mac);
	SaveHiddenHosts();
	emit HiddenHostsUpdated();
}

void Settings::LoadManualHosts(QSettings *qsettings)
{
	if(!qsettings)
		qsettings = &settings;
	manual_hosts.clear();

	int count = qsettings->beginReadArray("manual_hosts");
	for(int i=0; i<count; i++)
	{
		qsettings->setArrayIndex(i);
		ManualHost host = ManualHost::LoadFromSettings(qsettings);
		if(host.GetID() < 0)
			continue;
		if(manual_hosts_id_next <= host.GetID())
			manual_hosts_id_next = host.GetID() + 1;
		manual_hosts[host.GetID()] = host;
	}
	qsettings->endArray();
	emit ManualHostsUpdated();
}

void Settings::SaveManualHosts(QSettings *qsettings)
{
	if(!qsettings)
		qsettings = &settings;
	qsettings->beginWriteArray("manual_hosts");
	int i=0;
	for(const auto &host : manual_hosts)
	{
		qsettings->setArrayIndex(i);
		host.SaveToSettings(qsettings);
		i++;
	}
	qsettings->endArray();
}

int Settings::SetManualHost(const ManualHost &host)
{
	int id = host.GetID();
	if(id < 0)
		id = manual_hosts_id_next++;
	ManualHost save_host(id, host);
	manual_hosts[id] = std::move(save_host);
	SaveManualHosts();
	emit ManualHostsUpdated();
	return id;
}

void Settings::RemoveManualHost(int id)
{
	manual_hosts.remove(id);
	SaveManualHosts();
	emit ManualHostsUpdated();
}

void Settings::SetControllerMapping(const QString &vidpid, const QString &mapping)
{
	controller_mappings.insert(vidpid, mapping);
	SaveControllerMappings();
	emit ControllerMappingsUpdated();
}

void Settings::RemoveControllerMapping(const QString &vidpid)
{
	controller_mappings.remove(vidpid);
	SaveControllerMappings();
	emit ControllerMappingsUpdated();
}

void Settings::LoadControllerMappings(QSettings *qsettings)
{
	if(!qsettings)
		qsettings = &settings;
	controller_mappings.clear();

	int count = qsettings->beginReadArray("controller_mappings");
	for(int i=0; i<count; i++)
	{
		qsettings->setArrayIndex(i);
		QString vidpid = qsettings->value("vidpid").toString();
		controller_mappings.insert(vidpid, qsettings->value("controller_mapping").toString());
	}
	qsettings->endArray();
	emit ControllerMappingsUpdated();
}

void Settings::SaveControllerMappings(QSettings *qsettings)
{
	if(!qsettings)
		qsettings = &settings;
	qsettings->beginWriteArray("controller_mappings");
	int i=0;
	QMapIterator<QString, QString> j(controller_mappings);
	while (j.hasNext()) {
		qsettings->setArrayIndex(i);
		j.next();
		qsettings->setValue("vidpid", j.key());
		qsettings->setValue("controller_mapping", j.value());
		i++;
	}
	qsettings->endArray();
}

QString Settings::GetChiakiControllerButtonName(int button)
{
	switch(button)
	{
		case CHIAKI_CONTROLLER_BUTTON_CROSS      : return tr("Cross");
		case CHIAKI_CONTROLLER_BUTTON_MOON       : return tr("Moon");
		case CHIAKI_CONTROLLER_BUTTON_BOX        : return tr("Box");
		case CHIAKI_CONTROLLER_BUTTON_PYRAMID    : return tr("Pyramid");
		case CHIAKI_CONTROLLER_BUTTON_DPAD_LEFT  : return tr("D-Pad Left");
		case CHIAKI_CONTROLLER_BUTTON_DPAD_RIGHT : return tr("D-Pad Right");
		case CHIAKI_CONTROLLER_BUTTON_DPAD_UP    : return tr("D-Pad Up");
		case CHIAKI_CONTROLLER_BUTTON_DPAD_DOWN  : return tr("D-Pad Down");
		case CHIAKI_CONTROLLER_BUTTON_L1         : return tr("L1");
		case CHIAKI_CONTROLLER_BUTTON_R1         : return tr("R1");
		case CHIAKI_CONTROLLER_BUTTON_L3         : return tr("L3");
		case CHIAKI_CONTROLLER_BUTTON_R3         : return tr("R3");
		case CHIAKI_CONTROLLER_BUTTON_OPTIONS    : return tr("Options");
		case CHIAKI_CONTROLLER_BUTTON_SHARE      : return tr("Share");
		case CHIAKI_CONTROLLER_BUTTON_TOUCHPAD   : return tr("Touchpad");
		case CHIAKI_CONTROLLER_BUTTON_PS         : return tr("PS");
		case CHIAKI_CONTROLLER_ANALOG_BUTTON_L2  : return tr("L2");
		case CHIAKI_CONTROLLER_ANALOG_BUTTON_R2  : return tr("R2");
		case static_cast<int>(ControllerButtonExt::ANALOG_STICK_LEFT_X_UP)    : return tr("Left Stick Right");
		case static_cast<int>(ControllerButtonExt::ANALOG_STICK_LEFT_Y_UP)    : return tr("Left Stick Up");
		case static_cast<int>(ControllerButtonExt::ANALOG_STICK_RIGHT_X_UP)   : return tr("Right Stick Right");
		case static_cast<int>(ControllerButtonExt::ANALOG_STICK_RIGHT_Y_UP)   : return tr("Right Stick Up");
		case static_cast<int>(ControllerButtonExt::ANALOG_STICK_LEFT_X_DOWN)  : return tr("Left Stick Left");
		case static_cast<int>(ControllerButtonExt::ANALOG_STICK_LEFT_Y_DOWN)  : return tr("Left Stick Down");
		case static_cast<int>(ControllerButtonExt::ANALOG_STICK_RIGHT_X_DOWN) : return tr("Right Stick Left");
		case static_cast<int>(ControllerButtonExt::ANALOG_STICK_RIGHT_Y_DOWN) : return tr("Right Stick Down");
		case static_cast<int>(ControllerButtonExt::ANALOG_STICK_LEFT_X) : return tr("Left Stick X");
		case static_cast<int>(ControllerButtonExt::ANALOG_STICK_LEFT_Y) : return tr("Left Stick Y");
		case static_cast<int>(ControllerButtonExt::ANALOG_STICK_RIGHT_X) : return tr("Right Stick X");
		case static_cast<int>(ControllerButtonExt::ANALOG_STICK_RIGHT_Y) : return tr("Right Stick Y");
		case static_cast<int>(ControllerButtonExt::MISC1) : return tr("MIC");
		default: return "Unknown";
	}
}

void Settings::SetControllerButtonMapping(int chiaki_button, Qt::Key key)
{
	auto button_name = GetChiakiControllerButtonName(chiaki_button).replace(' ', '_').toLower();
	settings.setValue("keymap/" + button_name, QKeySequence(key).toString());
}

QMap<int, Qt::Key> Settings::GetControllerMapping()
{
	// Initialize with default values
	QMap<int, Qt::Key> result =
	{
		{CHIAKI_CONTROLLER_BUTTON_CROSS     , Qt::Key::Key_Return},
		{CHIAKI_CONTROLLER_BUTTON_MOON      , Qt::Key::Key_Backspace},
		{CHIAKI_CONTROLLER_BUTTON_BOX       , Qt::Key::Key_Backslash},
		{CHIAKI_CONTROLLER_BUTTON_PYRAMID   , Qt::Key::Key_C},
		{CHIAKI_CONTROLLER_BUTTON_DPAD_LEFT , Qt::Key::Key_Left},
		{CHIAKI_CONTROLLER_BUTTON_DPAD_RIGHT, Qt::Key::Key_Right},
		{CHIAKI_CONTROLLER_BUTTON_DPAD_UP   , Qt::Key::Key_Up},
		{CHIAKI_CONTROLLER_BUTTON_DPAD_DOWN , Qt::Key::Key_Down},
		{CHIAKI_CONTROLLER_BUTTON_L1        , Qt::Key::Key_2},
		{CHIAKI_CONTROLLER_BUTTON_R1        , Qt::Key::Key_3},
		{CHIAKI_CONTROLLER_BUTTON_L3        , Qt::Key::Key_5},
		{CHIAKI_CONTROLLER_BUTTON_R3        , Qt::Key::Key_6},
		{CHIAKI_CONTROLLER_BUTTON_OPTIONS   , Qt::Key::Key_O},
		{CHIAKI_CONTROLLER_BUTTON_SHARE     , Qt::Key::Key_F},
		{CHIAKI_CONTROLLER_BUTTON_TOUCHPAD  , Qt::Key::Key_T},
		{CHIAKI_CONTROLLER_BUTTON_PS        , Qt::Key::Key_Escape},
		{CHIAKI_CONTROLLER_ANALOG_BUTTON_L2 , Qt::Key::Key_1},
		{CHIAKI_CONTROLLER_ANALOG_BUTTON_R2 , Qt::Key::Key_4},
		{static_cast<int>(ControllerButtonExt::ANALOG_STICK_LEFT_X_UP)   , Qt::Key::Key_BracketRight},
		{static_cast<int>(ControllerButtonExt::ANALOG_STICK_LEFT_X_DOWN) , Qt::Key::Key_BracketLeft},
		{static_cast<int>(ControllerButtonExt::ANALOG_STICK_LEFT_Y_UP)   , Qt::Key::Key_Insert},
		{static_cast<int>(ControllerButtonExt::ANALOG_STICK_LEFT_Y_DOWN) , Qt::Key::Key_Delete},
		{static_cast<int>(ControllerButtonExt::ANALOG_STICK_RIGHT_X_UP)  , Qt::Key::Key_Equal},
		{static_cast<int>(ControllerButtonExt::ANALOG_STICK_RIGHT_X_DOWN), Qt::Key::Key_Minus},
		{static_cast<int>(ControllerButtonExt::ANALOG_STICK_RIGHT_Y_UP)  , Qt::Key::Key_PageUp},
		{static_cast<int>(ControllerButtonExt::ANALOG_STICK_RIGHT_Y_DOWN), Qt::Key::Key_PageDown}
	};

	// Then fill in from settings
	auto chiaki_buttons = result.keys();
	for(auto chiaki_button : chiaki_buttons)
	{
		auto button_name = GetChiakiControllerButtonName(chiaki_button).replace(' ', '_').toLower();
		if(settings.contains("keymap/" + button_name))
			result[static_cast<int>(chiaki_button)] = QKeySequence(settings.value("keymap/" + button_name).toString())[0].key();
	}

	return result;
}

void Settings::ClearKeyMapping()
{
	// Initialize with default values
	QMap<int, Qt::Key> result =
	{
		{CHIAKI_CONTROLLER_BUTTON_CROSS     , Qt::Key::Key_Return},
		{CHIAKI_CONTROLLER_BUTTON_MOON      , Qt::Key::Key_Backspace},
		{CHIAKI_CONTROLLER_BUTTON_BOX       , Qt::Key::Key_Backslash},
		{CHIAKI_CONTROLLER_BUTTON_PYRAMID   , Qt::Key::Key_C},
		{CHIAKI_CONTROLLER_BUTTON_DPAD_LEFT , Qt::Key::Key_Left},
		{CHIAKI_CONTROLLER_BUTTON_DPAD_RIGHT, Qt::Key::Key_Right},
		{CHIAKI_CONTROLLER_BUTTON_DPAD_UP   , Qt::Key::Key_Up},
		{CHIAKI_CONTROLLER_BUTTON_DPAD_DOWN , Qt::Key::Key_Down},
		{CHIAKI_CONTROLLER_BUTTON_L1        , Qt::Key::Key_2},
		{CHIAKI_CONTROLLER_BUTTON_R1        , Qt::Key::Key_3},
		{CHIAKI_CONTROLLER_BUTTON_L3        , Qt::Key::Key_5},
		{CHIAKI_CONTROLLER_BUTTON_R3        , Qt::Key::Key_6},
		{CHIAKI_CONTROLLER_BUTTON_OPTIONS   , Qt::Key::Key_O},
		{CHIAKI_CONTROLLER_BUTTON_SHARE     , Qt::Key::Key_F},
		{CHIAKI_CONTROLLER_BUTTON_TOUCHPAD  , Qt::Key::Key_T},
		{CHIAKI_CONTROLLER_BUTTON_PS        , Qt::Key::Key_Escape},
		{CHIAKI_CONTROLLER_ANALOG_BUTTON_L2 , Qt::Key::Key_1},
		{CHIAKI_CONTROLLER_ANALOG_BUTTON_R2 , Qt::Key::Key_4},
		{static_cast<int>(ControllerButtonExt::ANALOG_STICK_LEFT_X_UP)   , Qt::Key::Key_BracketRight},
		{static_cast<int>(ControllerButtonExt::ANALOG_STICK_LEFT_X_DOWN) , Qt::Key::Key_BracketLeft},
		{static_cast<int>(ControllerButtonExt::ANALOG_STICK_LEFT_Y_UP)   , Qt::Key::Key_Insert},
		{static_cast<int>(ControllerButtonExt::ANALOG_STICK_LEFT_Y_DOWN) , Qt::Key::Key_Delete},
		{static_cast<int>(ControllerButtonExt::ANALOG_STICK_RIGHT_X_UP)  , Qt::Key::Key_Equal},
		{static_cast<int>(ControllerButtonExt::ANALOG_STICK_RIGHT_X_DOWN), Qt::Key::Key_Minus},
		{static_cast<int>(ControllerButtonExt::ANALOG_STICK_RIGHT_Y_UP)  , Qt::Key::Key_PageUp},
		{static_cast<int>(ControllerButtonExt::ANALOG_STICK_RIGHT_Y_DOWN), Qt::Key::Key_PageDown}
	};

	// Then fill in from settings
	auto chiaki_buttons = result.keys();
	for(auto chiaki_button : chiaki_buttons)
	{
		auto button_name = GetChiakiControllerButtonName(chiaki_button).replace(' ', '_').toLower();
		if(settings.contains("keymap/" + button_name))
			settings.remove("keymap/" + button_name);
	}
}

QMap<Qt::Key, int> Settings::GetControllerMappingForDecoding()
{
	auto map = GetControllerMapping();
	QMap<Qt::Key, int> result;
	for(auto it = map.begin(); it != map.end(); ++it)
	{
		result[it.value()] = it.key();
	}
	return result;
}

// ---- UI overhaul settings (see settings.h) --------------------------------------------------

void Settings::SetShowStreamStats(bool enabled)
{
	const int level = GetStatsLevel();
	settings.setValue("settings/show_stream_stats", enabled);
	settings.setValue("settings/stats_level", enabled ? qMax(1, level) : 0);
}

int Settings::GetStatsLevel() const
{
	if(!settings.contains("settings/stats_level"))
		return GetShowStreamStats() ? 2 : 0;
	return qBound(0, settings.value("settings/stats_level").toInt(), 2);
}

void Settings::SetStatsLevel(int level)
{
	level = qBound(0, level, 2);
	settings.setValue("settings/stats_level", level);
	settings.setValue("settings/show_stream_stats", level > 0);
}

bool Settings::GetOnboardingDone() const
{
	if(!settings.contains("settings/onboarding_done"))
		return !registered_hosts.isEmpty();
	return settings.value("settings/onboarding_done").toBool();
}

static const char *ExpValue(const char *name)
{
	const char *v = chiaki_exp_get(name);
	return (v && *v) ? v : nullptr;
}

bool Settings::GetEffectiveFramePacing() const
{
	if(const char *e = ExpValue("CHIAKI_EXP_PACING"))
		return std::strtol(e, nullptr, 10) != 0;
	return GetFramePacing();
}

int Settings::GetEffectivePacerHoldUs() const
{
	if(const char *e = ExpValue("CHIAKI_EXP_PACER_HOLD_US"))
		return static_cast<int>(qBound(0LL, std::strtoll(e, nullptr, 10), 20000LL));
	return GetPacerHoldUs();
}

bool Settings::GetEffectiveAudioLowLatency() const
{
	if(const char *e = ExpValue("CHIAKI_EXP_AUDIO_LOWLAT"))
		return *e != '0';
	return GetAudioLowLatency();
}

bool Settings::GetEffectiveBtHaptics() const
{
	if(const char *e = ExpValue("CHIAKI_EXP_BT_HAPTICS"))
		return std::strtol(e, nullptr, 10) != 0;
	return GetBtHaptics();
}

double Settings::GetEffectiveBtHapticsGain() const
{
	if(const char *e = ExpValue("CHIAKI_EXP_BT_HAPTICS_GAIN"))
		return qBound(0.1, std::strtod(e, nullptr), 4.0);
	return GetBtHapticsGain();
}

int Settings::GetEffectiveHapticGate() const
{
	if(const char *e = ExpValue("CHIAKI_EXP_HAPTIC_GATE"))
		return static_cast<int>(qBound(0L, std::strtol(e, nullptr, 10), 60000L));
	return GetHapticGate();
}

bool Settings::GetEffectiveRumbleEvents() const
{
	if(const char *e = ExpValue("CHIAKI_EXP_RUMBLE_EVENTS"))
		return std::strtol(e, nullptr, 10) != 0;
	return GetRumbleEvents();
}

int Settings::GetEffectiveVulkanDecodeMode() const
{
	if(const char *e = ExpValue("CHIAKI_VK_DECODE"))
		return std::strtol(e, nullptr, 10) != 0 ? 1 : 2;
	return GetVulkanDecodeMode();
}

bool Settings::GetEffectiveD3D11VkBridge() const
{
	// Same rules as D3D11VkBridge::EnabledBySwitch: "0", "off", "false", "no" (any case) turn it off,
	// anything else set turns it on.
	if(const char *e = ExpValue("CHIAKI_D3D11_VK_BRIDGE"))
	{
		const QString v = QString::fromLatin1(e).trimmed().toLower();
		if(v.isEmpty())
			return GetD3D11VkBridge();
		return !(v == QLatin1String("0") || v == QLatin1String("off") || v == QLatin1String("false") || v == QLatin1String("no"));
	}
	return GetD3D11VkBridge();
}

QString Settings::GetEffectiveBalancedUpscaler() const
{
	if(const char *e = ExpValue("CHIAKI_EXP_UPSCALER"))
		return QString::fromLatin1(e);
	const QString v = GetBalancedUpscaler().trimmed();
	return v.isEmpty() ? QStringLiteral("spline16") : v;
}

bool Settings::GetEffectiveBalancedChromaLanczos() const
{
	if(const char *e = ExpValue("CHIAKI_EXP_CHROMA_LANCZOS"))
		return *e == '1';
	// The separate chroma scaling row is gone: ignore any old stored value.
	return false;
}

bool Settings::GetEffectiveBalancedDeband() const
{
	if(const char *e = ExpValue("CHIAKI_EXP_DEBAND"))
		return *e == '1';
	return GetBalancedDeband();
}

// DEFAULT Balanced sharpening in percent (0..100, step 5). THIS IS THE ONE PLACE TO CHANGE IT.
//   100 = RCAS SHARPNESS 0.0: the behaviour before this setting existed (strongest).
//    50 = RCAS SHARPNESS 1.0: matched a true 1440p picture's edge sharpness in the offline test.
// QML reads it via Chiaki.settings.upscaleSharpnessDefault, so the Settings page, the F1 panel
// and "Restore defaults" all follow this constant.
static constexpr int kUpscaleSharpnessDefault = 50;

int Settings::UpscaleSharpnessDefault()
{
	return kUpscaleSharpnessDefault;
}

static int SnapSharpnessPct(int pct)
{
	pct = qBound(0, pct, 100);
	return ((pct + 2) / 5) * 5; // step 5 caps the distinct compiled shader passes at 21
}

int Settings::GetUpscaleSharpness() const
{
	bool ok = false;
	const int v = settings.value("settings/upscale_sharpness", kUpscaleSharpnessDefault).toInt(&ok);
	return SnapSharpnessPct(ok ? v : kUpscaleSharpnessDefault);
}

void Settings::SetUpscaleSharpness(int pct)
{
	settings.setValue("settings/upscale_sharpness", SnapSharpnessPct(pct));
}

int Settings::GetEffectiveUpscaleSharpness() const
{
	if(const char *e = ExpValue("CHIAKI_EXP_UPSCALE_SHARPNESS"))
		return SnapSharpnessPct(std::atoi(e));
	return GetUpscaleSharpness();
}

static QString NormalizeSharpenMode(const QString &mode)
{
	const QString m = mode.trimmed().toLower();
	if(m == QLatin1String("rcas") || m == QLatin1String("classic"))
		return QStringLiteral("rcas");
	return QStringLiteral("zerowave");
}

QString Settings::GetSharpenMode() const
{
	return NormalizeSharpenMode(settings.value("settings/sharpen_mode", QStringLiteral("zerowave")).toString());
}

void Settings::SetSharpenMode(const QString &mode)
{
	settings.setValue("settings/sharpen_mode", NormalizeSharpenMode(mode));
}

QString Settings::GetEffectiveSharpenMode() const
{
	if(const char *e = ExpValue("CHIAKI_EXP_SHARPEN_MODE"))
		return NormalizeSharpenMode(QString::fromLatin1(e));
	return GetSharpenMode();
}

QByteArray Settings::UpscaleSharpnessToRcasDefine(int pct)
{
	return QByteArray::number(2.0 * (1.0 - SnapSharpnessPct(pct) / 100.0), 'f', 2);
}

