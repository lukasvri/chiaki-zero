// SPDX-License-Identifier: LicenseRef-AGPL-3.0-only-OpenSSL

// Pipeline timing: collects per-stage durations (render, swap, handoff ...) from anywhere in the
// GUI and writes one "[pipeline]" line every 5 s with avg / p95 / max in ms, so the whole path
// from decoded frame to screen can be measured in normal (non-debug) sessions.
// Snapshot() returns the last completed 5 s window (the numbers of the last logged line), for the
// in-stream stats overlay.
#pragma once

#include <QLoggingCategory>
#include <QMutex>
#include <QString>
#include <QVariantMap>

#include <algorithm>
#include <cstdint>
#include <map>
#include <string>
#include <vector>

#include <chiaki/time.h>

Q_DECLARE_LOGGING_CATEGORY(chiakiGui)

class PipelineStats
{
public:
	static void Record(const char *label, int64_t us)
	{
		if (!label || us < 0 || us > 2000000)
			return;
		Instance().Add(label, us);
	}

	// Last completed 5 s window: { "<label>": { avg, p50, p95, max (ms), n }, ..., "windowAgeMs": ms since
	// that window was closed }. Empty until the first window was logged.
	static QVariantMap Snapshot()
	{
		PipelineStats &s = Instance();
		QMutexLocker l(&s.mutex);
		QVariantMap out = s.last_window;
		if (s.last_window_us) {
			const int64_t now = static_cast<int64_t>(chiaki_time_now_monotonic_us());
			out.insert(QStringLiteral("windowAgeMs"), static_cast<double>(now - s.last_window_us) / 1000.0);
		}
		return out;
	}

private:
	static PipelineStats &Instance()
	{
		static PipelineStats s;
		return s;
	}

	void Add(const char *label, int64_t us)
	{
		QMutexLocker l(&mutex);
		auto &v = samples[label];
		if (v.size() < 4096)
			v.push_back(static_cast<int32_t>(us));
		const int64_t now = static_cast<int64_t>(chiaki_time_now_monotonic_us());
		if (!last_log_us)
			last_log_us = now;
		if (now - last_log_us < 5000000)
			return;
		last_log_us = now;
		QString line = QStringLiteral("[pipeline]");
		QVariantMap window;
		for (auto &kv : samples) {
			auto &s = kv.second;
			if (s.empty())
				continue;
			std::sort(s.begin(), s.end());
			double sum = 0;
			for (int32_t x : s)
				sum += x;
			const double avg = sum / s.size() / 1000.0;
			const double p95 = s[std::min(s.size() - 1, static_cast<size_t>(s.size() * 0.95))] / 1000.0;
			const double mx = s.back() / 1000.0;
			const double p50 = s[s.size() / 2] / 1000.0;
			window.insert(QString::fromStdString(kv.first), QVariantMap{
				{QStringLiteral("avg"), avg}, {QStringLiteral("p50"), p50}, {QStringLiteral("p95"), p95},
				{QStringLiteral("max"), mx}, {QStringLiteral("n"), static_cast<int>(s.size())}});
			line += QStringLiteral(" %1=%2/%3/%4/n%5")
				.arg(QString::fromStdString(kv.first))
				.arg(avg, 0, 'f', 2).arg(p95, 0, 'f', 2).arg(mx, 0, 'f', 2).arg(s.size());
			s.clear();
		}
		last_window = window;
		last_window_us = now;
		qCInfo(chiakiGui).noquote() << line;
	}

	QMutex mutex;
	std::map<std::string, std::vector<int32_t>> samples;
	int64_t last_log_us = 0;
	QVariantMap last_window;
	int64_t last_window_us = 0;
};
