// SPDX-License-Identifier: LicenseRef-AGPL-3.0-only-OpenSSL

#include <sessionlog.h>
#include <chiaki/log.h>

#include <QStandardPaths>
#include <QDir>
#include <QRegularExpression>
#include <QDateTime>
#include <QFile>
#include <QPair>
#include <QVector>

static void LogCb(ChiakiLogLevel level, const char *msg, void *user);

SessionLog::SessionLog(StreamSession *session, uint32_t level_mask, const QString &filename, bool sanitize)
	: session(session), log_filename(filename), shutdown(false), sanitize(sanitize)
{
	chiaki_log_init(&log, level_mask, LogCb, this);
	writer_thread = std::thread([this]() { WriterLoop(); });

	if(filename.isEmpty())
		CHIAKI_LOGI(&log, "Logging to file disabled");
	else
		CHIAKI_LOGI(&log, "Logging to file %s", filename.toLocal8Bit().constData());

	CHIAKI_LOGI(&log, "Chiaki Version " CHIAKI_VERSION);
}

SessionLog::~SessionLog()
{
	PrepareShutdown();
}

void SessionLog::PrepareShutdown()
{
	// Stop accepting new async entries, then drain and join the background writer thread.
	shutdown.storeRelaxed(true);
	{
		std::lock_guard<std::mutex> lock(queue_mutex);
		writer_stop = true;
	}
	queue_cv.notify_all();
	if(writer_thread.joinable())
		writer_thread.join();
}

void SessionLog::WriteEntry(QFile *file, const LogEntry &entry)
{
	const QString raw = QString::fromUtf8(entry.message);
	const QString sanitized_msg = sanitize ? SanitizeLogMessage(raw) : raw;
	const QByteArray sanitized_utf8 = sanitized_msg.toUtf8();
	chiaki_log_cb_print(entry.level, sanitized_utf8.constData(), nullptr);

	if(file && file->isOpen())
	{
		static const QString date_format = QStringLiteral("yyyy-MM-dd HH:mm:ss:zzzzzz");
		const QString str = QStringLiteral("[%1] [%2] %3\n").arg(
				entry.timestamp.toString(date_format),
				QString(chiaki_log_level_char(entry.level)),
				sanitized_msg);
		file->write(str.toLocal8Bit());
	}
}

void SessionLog::WriterLoop()
{
	QFile local_file;
	QFile *file_ptr = nullptr;
	if(!log_filename.isEmpty())
	{
		local_file.setFileName(log_filename);
		if(local_file.open(QIODevice::ReadWrite))
			file_ptr = &local_file;
		else
			chiaki_log_cb_print(CHIAKI_LOG_WARNING, "Failed to open session log file for writing", nullptr);
	}

	std::deque<LogEntry> batch;
	for(;;)
	{
		{
			std::unique_lock<std::mutex> lock(queue_mutex);
			queue_cv.wait(lock, [this]() { return writer_stop || !queue.empty(); });
			if(queue.empty() && writer_stop)
				break;
			batch.swap(queue);
		}
		for(const LogEntry &entry : batch)
			WriteEntry(file_ptr, entry);
		batch.clear();
		if(file_ptr)
			file_ptr->flush();
	}
	if(file_ptr)
	{
		file_ptr->flush();
		file_ptr->close();
	}
}

void SessionLog::Log(ChiakiLogLevel level, const char *msg)
{
	if(!msg)
		return;
	bool queued = false;
	if(!shutdown.loadRelaxed())
	{
		constexpr size_t kMaxQueuedLogEntries = 4096;
		std::lock_guard<std::mutex> lock(queue_mutex);
		if(!writer_stop && queue.size() < kMaxQueuedLogEntries)
		{
			queue.push_back(LogEntry{ QDateTime::currentDateTime(), level, QByteArray(msg) });
			queued = true;
		}
	}
	if(queued)
	{
		queue_cv.notify_one();
		return;
	}
	const QString sanitized_msg = sanitize ? SanitizeLogMessage(QString::fromUtf8(msg)) : QString::fromUtf8(msg);
	const QByteArray sanitized_utf8 = sanitized_msg.toUtf8();
	chiaki_log_cb_print(level, sanitized_utf8.constData(), nullptr);
}

class SessionLogPrivate
{
	public:
		static void Log(SessionLog *log, ChiakiLogLevel level, const char *msg) { log->Log(level, msg); }
};

static void LogCb(ChiakiLogLevel level, const char *msg, void *user)
{
	auto log = reinterpret_cast<SessionLog *>(user);
	SessionLogPrivate::Log(log, level, msg);
}

// Heap-allocated regexes that intentionally outlive static destruction,
// preventing use-after-free when background threads (e.g. takion) log
// while the process is shutting down.
static const QRegularExpression &sanitize_ipv4_re()
{
	static const auto *re = new QRegularExpression(
		R"(\b(?:(?:25[0-5]|2[0-4]\d|1\d\d|[1-9]?\d)\.){3}(?:25[0-5]|2[0-4]\d|1\d\d|[1-9]?\d)\b)");
	return *re;
}
static const QRegularExpression &sanitize_ipv6_re()
{
	static const auto *re = new QRegularExpression(
		R"((?<![0-9A-Za-z])\[?(?:(?:[0-9A-Fa-f]{1,4}:){3,7}[0-9A-Fa-f]{1,4}|(?:[0-9A-Fa-f]{0,4}:){0,7}::(?:[0-9A-Fa-f]{0,4}:){0,7}[0-9A-Fa-f]{0,4})\]?(?![0-9A-Za-z]))");
	return *re;
}
static const QRegularExpression &sanitize_labeled_secret_re()
{
	static const auto *re = new QRegularExpression(
		R"((((?:console|host|server|session|account|psn|public|remote)\s+(?:id|ip|address)|duid)\s*:\s*)([^\s,;]+))",
		QRegularExpression::CaseInsensitiveOption);
	return *re;
}
static const QRegularExpression &sanitize_session_id_token_re()
{
	static const auto *re = new QRegularExpression(
		R"((session\s+id\s+)([A-Za-z0-9+/=_-]{8,}))",
		QRegularExpression::CaseInsensitiveOption);
	return *re;
}
static const QRegularExpression &sanitize_uuid_re()
{
	static const auto *re = new QRegularExpression(
		R"(\b[0-9a-fA-F]{8}-[0-9a-fA-F]{4}-[1-5][0-9a-fA-F]{3}-[89abAB][0-9a-fA-F]{3}-[0-9a-fA-F]{12}\b)");
	return *re;
}
// The id of a console is its MAC address, too short for sanitize_long_hex_re
static const QRegularExpression &sanitize_console_id_re()
{
	static const auto *re = new QRegularExpression(
		R"((\b(?:id|mac)[\s:]+)[0-9A-F]{12}\b)", QRegularExpression::CaseInsensitiveOption);
	return *re;
}
static const QRegularExpression &sanitize_long_hex_re()
{
	static const auto *re = new QRegularExpression(
		R"(\b[a-fA-F0-9]{16,}\b)");
	return *re;
}
static const QRegularExpression &sanitize_account_id_re()
{
	static const auto *re = new QRegularExpression(
		R"((account(?:_id)?\s*=\s*)([^\s,;]+))", QRegularExpression::CaseInsensitiveOption);
	return *re;
}
static const QRegularExpression &sanitize_duid_re()
{
	static const auto *re = new QRegularExpression(
		R"((duid\s*=\s*)([^\s,;]+))", QRegularExpression::CaseInsensitiveOption);
	return *re;
}
static const QRegularExpression &sanitize_session_id_eq_re()
{
	static const auto *re = new QRegularExpression(
		R"((session\s+id\s*=\s*)([^\s,;]+))", QRegularExpression::CaseInsensitiveOption);
	return *re;
}

QString SanitizeLogMessage(const QString &msg)
{
	QString sanitized = msg;

	sanitized.replace(sanitize_ipv4_re(), QStringLiteral("<redacted-ipv4>"));
	sanitized.replace(sanitize_ipv6_re(), QStringLiteral("<redacted-ipv6>"));
	sanitized.replace(sanitize_labeled_secret_re(), QStringLiteral("\\1<redacted>"));
	sanitized.replace(sanitize_account_id_re(), QStringLiteral("\\1<redacted>"));
	sanitized.replace(sanitize_duid_re(), QStringLiteral("\\1<redacted>"));
	sanitized.replace(sanitize_session_id_eq_re(), QStringLiteral("\\1<redacted>"));
	sanitized.replace(sanitize_session_id_token_re(), QStringLiteral("\\1<redacted>"));
	sanitized.replace(sanitize_uuid_re(), QStringLiteral("<redacted-uuid>"));

	sanitized.replace(sanitize_console_id_re(), QStringLiteral("\\1<redacted>"));

	// Catch unlabeled long hex identifiers, such as device UIDs.
	sanitized.replace(sanitize_long_hex_re(), QStringLiteral("<redacted-hex>"));

	return sanitized;
}

bool SessionLogSelfTest()
{
	bool all = true;
	const auto check = [&all](const char *line, const char *hidden, const char *kept) {
		const QString sanitized = SanitizeLogMessage(QString::fromLatin1(line));
		if(!sanitized.contains(QLatin1String(kept)) || (hidden[0] && sanitized.contains(QLatin1String(hidden))))
		{
			CHIAKI_LOGE(nullptr, "Session log selftest: \"%s\" became \"%s\"", line, sanitized.toUtf8().constData());
			all = false;
		}
	};
	check("Regist connected to 192.168.1.20, sending request", "192.168.1.20", "sending request");
	check("Trying to request session from fe80::1234:5678:9abc:def0:9295", "5678", "Trying to request session");
	check("Discovery Service detected new host with id 0123456789AB", "0123456789AB", "detected new host");
	check("no console with id mac:0123456789ab", "0123456789ab", "no console");
	check("Device 0123456789ABCDEF0123456789ABCDEF found", "0123456789ABCDEF", "found");
	// The app reads why linking failed from these lines (registReasonFromLog)
	check("Regist failed to getaddrinfo on 192.168.1.20", "192.168.1.20", "failed to getaddrinfo");
	check("Regist timed out waiting for search response", "", "timed out waiting for search response");
	check("Regist connect failed, error: 10061. Trying next address...", "", "Regist connect failed");
	check("Regist received HTTP code 403", "", "HTTP code 403");
	check("Reported Application Reason: 0x80108b09 (Regist failed, probably invalid PIN)", "", "probably invalid PIN");
	CHIAKI_LOGI(nullptr, "Session log selftest: %s", all ? "all PASS" : "FAILURES");
	return all;
}

#define KEEP_LOG_FILES_COUNT 5

QString GetLogBaseDir()
{
	auto base_dir = QStandardPaths::writableLocation(QStandardPaths::AppDataLocation);
	if(base_dir.isEmpty())
		return QString();

	QDir dir(base_dir);
	if(!dir.mkpath("log"))
		return QString();
	if(!dir.cd("log"))
		return QString();

	return dir.absolutePath();
}

QString CreateLogFilename()
{
	static const QString date_format = "yyyy-MM-dd_HH-mm-ss-zzzzzz";
	static const QString session_log_wildcard = "chiaki_session_*.log";
	static const QRegularExpression session_log_regex("chiaki_session_(.*).log");

	QString dir_str = GetLogBaseDir();
	if(dir_str.isEmpty())
		return QString();
	QDir dir = QDir(dir_str);

	dir.setNameFilters({ session_log_wildcard });
	auto existing_files = dir.entryList();
	QVector<QPair<QString, QDateTime>> existing_files_date;
	existing_files_date.resize(existing_files.count());
	std::transform(existing_files.begin(), existing_files.end(), existing_files_date.begin(), [](const QString &filename) {
		QDateTime date;
		auto match = session_log_regex.match(filename);
		if(match.hasMatch())
			date = QDateTime::fromString(match.captured(1), date_format);
		return QPair<QString, QDateTime>(filename, date);
	});
	std::sort(existing_files_date.begin(), existing_files_date.end(), [](const QPair<QString, QDateTime> &a, const QPair<QString, QDateTime> &b) {
		return a.second > b.second;
	});

	for(int i=KEEP_LOG_FILES_COUNT; i<existing_files_date.count(); i++)
	{
		const auto &pair = existing_files_date[i];
		if(!pair.second.isValid())
			break;
		dir.remove(pair.first);
	}

	QString filename = "chiaki_session_" + QDateTime::currentDateTime().toString(date_format) + ".log";
	return dir.absoluteFilePath(filename);
}
