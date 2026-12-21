// SPDX-License-Identifier: LicenseRef-AGPL-3.0-only-OpenSSL

#ifndef CHIAKI_SESSIONLOG_H
#define CHIAKI_SESSIONLOG_H

#include <chiaki/log.h>

#include <QString>
#include <QDir>
#include <QByteArray>
#include <QDateTime>
#include <QAtomicInteger>

#include <condition_variable>
#include <deque>
#include <mutex>
#include <thread>

class QFile;
class StreamSession;

class SessionLog
{
	friend class SessionLogPrivate;

	private:
		struct LogEntry
		{
			QDateTime timestamp;
			ChiakiLogLevel level;
			QByteArray message;
		};

		StreamSession *session;
		ChiakiLog log;
		QString log_filename;
		QAtomicInteger<bool> shutdown;
		bool sanitize;

		std::mutex queue_mutex;
		std::condition_variable queue_cv;
		std::deque<LogEntry> queue;
		bool writer_stop = false;
		std::thread writer_thread;

		void Log(ChiakiLogLevel level, const char *msg);
		void WriterLoop();
		void WriteEntry(QFile *file, const LogEntry &entry);

	public:
		SessionLog(StreamSession *session, uint32_t level_mask, const QString &filename, bool sanitize);
		~SessionLog();

		ChiakiLog *GetChiakiLog()	{ return &log; }
		void PrepareShutdown();
};

/** Takes addresses and ids out of a log line. Keys must not get into a line at all, see chiaki/log.h. */
QString SanitizeLogMessage(const QString &msg);
bool SessionLogSelfTest();

QString GetLogBaseDir();
QString CreateLogFilename();

#endif //CHIAKI_SESSIONLOG_H
