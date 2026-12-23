// SPDX-License-Identifier: LicenseRef-AGPL-3.0-only-OpenSSL

#ifndef CHIAKI_DISCOVERYMANAGER_H
#define CHIAKI_DISCOVERYMANAGER_H

#include <chiaki/discoveryservice.h>

#include "host.h"

#include <QObject>
#include <QList>
#include <QHash>

struct DiscoveryHost
{
	bool ps5;
	ChiakiDiscoveryHostState state;
	ChiakiTarget target;
	uint16_t host_request_port;
#define STRING_MEMBER(name) QString name;
	CHIAKI_DISCOVERY_HOST_STRING_FOREACH(STRING_MEMBER)
#undef STRING_MEMBER

	HostMAC GetHostMAC() const;
};

Q_DECLARE_METATYPE(DiscoveryHost)

struct ManualService
{
	~ManualService() { if(service_active) chiaki_discovery_service_fini(&service); }

	class DiscoveryManager *manager;
	bool discovered = false;
	DiscoveryHost discovery_host;
	ChiakiDiscoveryService service;
	bool service_active = false; // only a service that started may be cleaned up
};

// One-shot unicast discovery of a single address (the "enter an IP" probe). Same discovery service as the
// manual hosts use, so no extra socket type competes for the discovery ports.
struct ProbeService
{
	~ProbeService() { if(service_active) chiaki_discovery_service_fini(&service); }

	class DiscoveryManager *manager;
	int probe_id;
	QString address;
	ChiakiDiscoveryService service;
	bool service_active = false; // only a service that started may be cleaned up
};

/**
 * Which consoles answered a broadcast on this network a moment ago, so they are in the same house, however their address
 * is routed. The search is off while a stream runs; that time does not count.
 */
class BroadcastAnswers
{
	public:
		static constexpr uint64_t KEEP_MS = 60 * 1000;

		void Heard(const HostMAC &mac, uint64_t now_ms) { heard[mac.GetValue()] = SearchedMs(now_ms); }
		void SearchOff(uint64_t now_ms) { off_since_ms = now_ms; }
		void SearchOn(uint64_t now_ms)
		{
			if(off_since_ms)
				off_ms += now_ms - off_since_ms;
			off_since_ms = 0;
		}
		void Forget() { heard.clear(); }
		bool Recent(const HostMAC &mac, uint64_t now_ms) const
		{
			const auto it = heard.constFind(mac.GetValue());
			return it != heard.constEnd() && SearchedMs(now_ms) - it.value() < KEEP_MS;
		}

	private:
		QHash<uint64_t, uint64_t> heard; // MAC -> SearchedMs()
		uint64_t off_since_ms = 0, off_ms = 0;
		uint64_t SearchedMs(uint64_t now_ms) const { return (off_since_ms ? off_since_ms : now_ms) - off_ms; }
};

class Settings;

class DiscoveryManager : public QObject
{
	Q_OBJECT

	friend class DiscoveryManagerPrivate;

	private:
		ChiakiLog log;
		QList<ChiakiDiscoveryService> services;
		ChiakiDiscoveryService service;
		ChiakiDiscoveryService service_ipv6;
		bool service_active;
		bool service_active_ipv6;
		QList<DiscoveryHost> hosts;
		BroadcastAnswers broadcast_answers;
		uint64_t search_since_ms = 0; // 0 while the search is off
		uint64_t woke_ms = 0;
		Settings *settings = {};
		QHash<QString, ManualService*> manual_services;
		QHash<int, ProbeService*> probes;
		int next_probe_id = 1;

		void FinishProbe(int probe_id, bool found, const DiscoveryHost &host);

	private slots:
		void DiscoveryServiceHosts(QList<DiscoveryHost> hosts);
		void UpdateManualServices();
		void ProbeHostReceived(int probe_id, DiscoveryHost host);

	public:
		explicit DiscoveryManager(QObject *parent = nullptr);
		~DiscoveryManager();

		void SetActive(bool active);
		void SetSettings(Settings *settings);

		void SendWakeup(const QString &host, const QByteArray &regist_key, bool ps5);

		bool GetActive() const { return service_active; }
		const QList<DiscoveryHost> GetHosts() const;
		/// The console is on this network: it answers a broadcast now or did within the last minute of searching
		bool AnsweredBroadcast(const HostMAC &mac) const;
		/// The search is on for so long that a console that is there has answered
		bool SearchSettled() const;
		/// The PC slept, and may be somewhere else now
		void WokeUp();

		// Sends discovery requests (PS4 port 987 and PS5 port 9302) to one address (IPv4/IPv6 literal or a
		// hostname) for up to timeout_ms. Emits ProbeFinished exactly once. Works with discovery off.
		void Probe(const QString &address, int timeout_ms = 2500);

	signals:
		void HostsUpdated();
		void ProbeFinished(const QString &address, bool found, const DiscoveryHost &host);
};

// Runs in chiaki.exe --test-stream-profiles
bool DiscoverySelfTest();

#endif //CHIAKI_DISCOVERYMANAGER_H
