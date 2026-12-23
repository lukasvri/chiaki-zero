// SPDX-License-Identifier: LicenseRef-AGPL-3.0-only-OpenSSL

#include <discoverymanager.h>
#include <exception.h>
#include <settings.h>
#include <chiaki/time.h>

#include <cstring>

#include <QCoreApplication>
#include <QTimer>

#ifdef _WIN32
#include <winsock2.h>
#include <iphlpapi.h>
#else
#include <netinet/in.h>
#include <sys/types.h>
#include <sys/socket.h>
#include <netdb.h>
#include <net/if.h>
#include <ifaddrs.h>
#endif

#define PING_MS		500
#define HOSTS_MAX	16
#define DROP_PINGS	3
#define SETTLE_MS	3000 // more than DROP_PINGS pings, for a slow Wi-Fi

HostMAC DiscoveryHost::GetHostMAC() const
{
	QByteArray data = QByteArray::fromHex(host_id.toUtf8());
	if(data.size() != 6)
	{
		fprintf(stderr, "Invalid mac received %s", host_id.toUtf8().constData());
		return HostMAC();
	}
	return HostMAC((uint8_t *)data.constData());
}

static void DiscoveryServiceHostsCallback(ChiakiDiscoveryHost *hosts, size_t hosts_count, void *user);
static void DiscoveryServiceHostsManualCallback(ChiakiDiscoveryHost *hosts, size_t hosts_count, void *user);
static void DiscoveryServiceHostsProbeCallback(ChiakiDiscoveryHost *hosts, size_t hosts_count, void *user);

DiscoveryManager::DiscoveryManager(QObject *parent) : QObject(parent)
{
	chiaki_log_init(&log, CHIAKI_LOG_ALL & ~CHIAKI_LOG_VERBOSE, chiaki_log_cb_print, nullptr);

	service_active = false;
	service_active_ipv6 = false;
}

DiscoveryManager::~DiscoveryManager()
{
	if(service_active)
		chiaki_discovery_service_fini(&service);
	if(service_active_ipv6)
		chiaki_discovery_service_fini(&service_ipv6);
	qDeleteAll(manual_services);
	qDeleteAll(probes);
}

void DiscoveryManager::SetActive(bool active)
{
	if(service_active == active && service_active_ipv6 == active)
		return;

	search_since_ms = active ? chiaki_time_now_monotonic_ms() : 0;
	if(active)
	{
		// Which way Play takes can depend on it, and nothing else tells when no console answers
		QTimer::singleShot(SETTLE_MS + 100, this, [this]() { if(SearchSettled()) emit HostsUpdated(); });
		broadcast_answers.SearchOn(chiaki_time_now_monotonic_ms());
		if(!service_active)
		{
			ChiakiDiscoveryServiceOptions options = {};
			options.ping_ms = PING_MS;
			options.hosts_max = HOSTS_MAX;
			options.host_drop_pings = DROP_PINGS;
			options.cb = DiscoveryServiceHostsCallback;
			options.cb_user = this;

			struct sockaddr_in in_addr = {};
			in_addr.sin_family = AF_INET;
			in_addr.sin_addr.s_addr = 0xffffffff; // 255.255.255.255
			struct sockaddr_storage addr;
			memcpy(&addr, &in_addr, sizeof(in_addr));
			options.send_addr = &addr;
			options.send_addr_size = sizeof(in_addr);
			options.send_host = nullptr;
			options.broadcast_addrs = nullptr;
			options.broadcast_num = 0;
			QList<int32_t> broadcast_addresses;
			bool status = false;
#ifdef _WIN32
			uint8_t loc_address[4] = {0};
			uint8_t loc_mask[4] = {0};
			uint8_t loc_broadcast[4] = {0};
			PIP_ADAPTER_INFO pAdapterInfo;
			PIP_ADAPTER_INFO pAdapter = NULL;
#define MALLOC(x) HeapAlloc(GetProcessHeap(), 0, (x))
#define FREE(x) HeapFree(GetProcessHeap(), 0, (x))
			DWORD dwRetVal = 0;
			ULONG ulOutBufLen = sizeof (IP_ADAPTER_INFO);
			pAdapterInfo = (IP_ADAPTER_INFO *) MALLOC(sizeof (IP_ADAPTER_INFO));
			if (pAdapterInfo == NULL) {
				CHIAKI_LOGE(&log, "Error allocating memory needed to call GetAdaptersinfo\n");
				return;
			}
			if (GetAdaptersInfo(pAdapterInfo, &ulOutBufLen) == ERROR_BUFFER_OVERFLOW) {
				FREE(pAdapterInfo);
				pAdapterInfo = (IP_ADAPTER_INFO *) MALLOC(ulOutBufLen);
				if (pAdapterInfo == NULL) {
					CHIAKI_LOGE(&log, "Error allocating memory needed to call GetAdaptersinfo\n");
					return;
				}
			}

			if ((dwRetVal = GetAdaptersInfo(pAdapterInfo, &ulOutBufLen)) == NO_ERROR) {
				pAdapter = pAdapterInfo;
				while (pAdapter) {
					if(pAdapter->Type != IF_TYPE_IEEE80211 && pAdapter->Type != MIB_IF_TYPE_ETHERNET)
					{
						pAdapter = pAdapter->Next;
						continue;
					}
					for(IP_ADDR_STRING *str = &pAdapter->IpAddressList; str != NULL; str = str->Next)
					{
						if(strcmp(str->IpAddress.String, "") == 0)
						{
							continue;
						}
						if(strcmp(str->IpAddress.String, "0.0.0.0") == 0)
						{
							continue;
						}
						inet_pton(AF_INET, str->IpAddress.String, &loc_address);
						inet_pton(AF_INET, str->IpMask.String, &loc_mask);
						for(int i = 0; i < 4; i++)
						{
							loc_broadcast[i] = loc_address[i] | ~loc_mask[i];
						}
						uint32_t final = 0;
						memcpy(&final, &loc_broadcast, 4);
						char address[INET_ADDRSTRLEN];
						inet_ntop(AF_INET, &loc_broadcast, address, INET_ADDRSTRLEN);
						if(!broadcast_addresses.contains(final))
							broadcast_addresses.append(final);
						status = true;
					}
					pAdapter = pAdapter->Next;
				}
			} else {
				CHIAKI_LOGE(&log, "GetAdaptersInfo failed with error: %d\n", dwRetVal);

			}
			if (pAdapterInfo)
				FREE(pAdapterInfo);
#undef MALLOC
#undef FREE
#else
			struct ifaddrs *local_addrs, *current_addr;
			struct sockaddr_in *res4 = NULL;

			struct addrinfo hints;
			memset(&hints, 0, sizeof hints);
			hints.ai_family = AF_INET;
			hints.ai_socktype = SOCK_DGRAM;

			if(getifaddrs(&local_addrs) != 0)
			{
				CHIAKI_LOGE(&log, "Couldn't get local address");
				return;
			}
			for (current_addr = local_addrs; current_addr != NULL; current_addr = current_addr->ifa_next)
			{
				if (current_addr->ifa_addr == NULL)
					continue;
				if ((current_addr->ifa_flags & (IFF_UP|IFF_RUNNING|IFF_LOOPBACK|IFF_BROADCAST)) != (IFF_UP|IFF_RUNNING|IFF_BROADCAST))
					continue;
				switch (current_addr->ifa_addr->sa_family)
				{
					case AF_INET:
						res4 = (struct sockaddr_in *)current_addr->ifa_broadaddr;
						if(!broadcast_addresses.contains(res4->sin_addr.s_addr))
							broadcast_addresses.append(res4->sin_addr.s_addr);
						break;
					default:
						continue;
				}
				status = true;
			}
			freeifaddrs(local_addrs);
#endif
			if(status)
			{
				options.broadcast_addrs = (struct sockaddr_storage *)malloc(broadcast_addresses.size() * sizeof(struct sockaddr_storage));
				if(!options.broadcast_addrs)
				{
					CHIAKI_LOGE(&log, "Error allocating memory for broadcast addresses!");
					return;
				}
				for(int i = 0; i < broadcast_addresses.size(); i++)
				{
					struct sockaddr_in in_addr_broadcast = {};
					in_addr_broadcast.sin_family = AF_INET;
					in_addr_broadcast.sin_addr.s_addr = broadcast_addresses[i];
					memcpy(&options.broadcast_addrs[i], &in_addr_broadcast, sizeof(in_addr_broadcast));
					options.broadcast_num++;
				}
			}
			else
				CHIAKI_LOGW(&log, "No external broadcast addresses found!");
			ChiakiErrorCode err = chiaki_discovery_service_init(&service, &options, &log);
			if(options.broadcast_addrs)
				free(options.broadcast_addrs);
			if(err != CHIAKI_ERR_SUCCESS)
			{
				service_active = false;
				CHIAKI_LOGE(&log, "DiscoveryManager failed to init Discovery Service IPV4");
				return;
			}
			else
				service_active = true;
		}
		if(!service_active_ipv6)
		{
			ChiakiDiscoveryServiceOptions options_ipv6 = {};
			options_ipv6.ping_ms = PING_MS;
			options_ipv6.hosts_max = HOSTS_MAX;
			options_ipv6.host_drop_pings = DROP_PINGS;
			options_ipv6.cb = DiscoveryServiceHostsCallback;
			options_ipv6.cb_user = this;
			struct sockaddr_in6 in_addr_ipv6 = {};
			in_addr_ipv6.sin6_family = AF_INET6;
			inet_pton(AF_INET6, "FF02::1", &in_addr_ipv6.sin6_addr);
			struct sockaddr_storage addr_ipv6;
			memcpy(&addr_ipv6, &in_addr_ipv6, sizeof(in_addr_ipv6));
			options_ipv6.send_addr = &addr_ipv6;
			options_ipv6.send_addr_size = sizeof(in_addr_ipv6);
			options_ipv6.send_host = nullptr;

			ChiakiErrorCode err = chiaki_discovery_service_init(&service_ipv6, &options_ipv6, &log);
			if(err != CHIAKI_ERR_SUCCESS)
			{
				service_active_ipv6 = false;
				CHIAKI_LOGE(&log, "DiscoveryManager failed to init Discovery Service IPV6");
			}
			else
				service_active_ipv6 = true;
		}

		UpdateManualServices();
	}
	else
	{
		if(service_active)
		{
			chiaki_discovery_service_fini(&service);
			service_active = false;
		}
		if(service_active_ipv6)
		{
			chiaki_discovery_service_fini(&service_ipv6);
			service_active_ipv6 = false;
		}
		qDeleteAll(manual_services);
		manual_services.clear();

		DiscoveryServiceHosts({});
		broadcast_answers.SearchOff(chiaki_time_now_monotonic_ms());
	}

}

void DiscoveryManager::SetSettings(Settings *settings)
{
	this->settings = settings;
	chiaki_log_set_level(&log, settings->GetLogLevelMask());
	connect(settings, &Settings::ManualHostsUpdated, this, &DiscoveryManager::UpdateManualServices);
	connect(settings, &Settings::RegisteredHostsUpdated, this, &DiscoveryManager::UpdateManualServices);
	UpdateManualServices();
}

void DiscoveryManager::SendWakeup(const QString &host, const QByteArray &regist_key, bool ps5)
{
	QByteArray key = regist_key;
	for(size_t i=0; i<key.size(); i++)
	{
		if(!key.at(i))
		{
			key.resize(i);
			break;
		}
	}

	bool ok;
	uint64_t credential = (uint64_t)QString::fromUtf8(key).toULongLong(&ok, 16);
	if(key.size() > 8 || !ok)
	{
		CHIAKI_LOGE(&log, "DiscoveryManager got invalid regist key for wakeup");
		throw Exception("Invalid regist key", Exception::Kind::SavedLink);
	}
	char *ipv6 = strchr(host.toUtf8().data(), ':');
	ChiakiErrorCode err;
	if(ipv6)
		err = chiaki_discovery_wakeup(&log, service_active_ipv6 ? &service_ipv6.discovery : nullptr, host.toUtf8().constData(), credential, ps5);
	else
		err = chiaki_discovery_wakeup(&log, service_active ? &service.discovery : nullptr, host.toUtf8().constData(), credential, ps5);

	if(err != CHIAKI_ERR_SUCCESS)
		throw Exception(QString("Failed to send Packet: %1").arg(chiaki_error_string(err)), Exception::Kind::Wakeup);
}

const QList<DiscoveryHost> DiscoveryManager::GetHosts() const
{
	QList<DiscoveryHost> ret = hosts;
	QSet<QString> discovered_hosts;
	for(const auto &host : std::as_const(ret))
		discovered_hosts.insert(host.host_addr);
	for(auto s : std::as_const(manual_services))
		if(s->discovered && !discovered_hosts.contains(s->discovery_host.host_addr))
			ret.append(s->discovery_host);
	return ret;
}

bool DiscoveryManager::AnsweredBroadcast(const HostMAC &mac) const
{
	for(const auto &host : hosts)
		if(host.GetHostMAC() == mac)
			return true;
	return broadcast_answers.Recent(mac, chiaki_time_now_monotonic_ms());
}

bool DiscoveryManager::SearchSettled() const
{
	return search_since_ms && chiaki_time_now_monotonic_ms() - search_since_ms >= SETTLE_MS;
}

void DiscoveryManager::WokeUp()
{
	// The list stays: the search reports only changes, and drops a console that does not answer any more in 2 s
	broadcast_answers.Forget();
	woke_ms = chiaki_time_now_monotonic_ms();
}

void DiscoveryManager::DiscoveryServiceHosts(QList<DiscoveryHost> hosts)
{
	// Only changes come here, so those of the old list were heard until now, or until the PC went to sleep
	const uint64_t now_ms = chiaki_time_now_monotonic_ms();
	if(!woke_ms || now_ms - woke_ms > 10000)
		for(const auto &host : std::as_const(this->hosts))
			broadcast_answers.Heard(host.GetHostMAC(), now_ms);
	this->hosts = std::move(hosts);
	emit HostsUpdated();
}

void DiscoveryManager::UpdateManualServices()
{
	if(!settings || (!service_active && !service_active_ipv6))
		return;

	QSet<QString> hosts;
	for(const auto &host : settings->GetManualHosts())
		if(settings->GetRegisteredHostRegistered(host.GetMAC()))
			hosts.insert(host.GetHost());

	const auto keys = manual_services.keys();
	for(const auto &key : keys)
		if(!hosts.contains(key))
			delete manual_services.take(key);

	for(const auto &host : std::as_const(hosts))
	{
		if(manual_services.contains(host))
			continue;

		ManualService *s = new ManualService;
		s->manager = this;
		manual_services[host] = s;

		ChiakiDiscoveryServiceOptions options = {};
		options.ping_ms = PING_MS;
		options.ping_initial_ms = PING_MS;
		options.hosts_max = 1;
		options.host_drop_pings = DROP_PINGS;
		options.cb = DiscoveryServiceHostsManualCallback;
		options.cb_user = s;

		QByteArray host_utf8 = host.toUtf8();
		options.send_host = host_utf8.data();
		char *ipv6 = strchr(options.send_host, ':');
		struct sockaddr_storage addr;
		if(ipv6)
		{
			addr.ss_family = AF_INET6;
			options.send_addr = &addr;
			options.send_addr_size = sizeof(struct sockaddr_in6);
		}
		else
		{
			addr.ss_family = AF_INET;
			options.send_addr = &addr;
			options.send_addr_size = sizeof(struct sockaddr_in);
		}
		ChiakiErrorCode err = chiaki_discovery_service_init(&s->service, &options, &log);
		if(err != CHIAKI_ERR_SUCCESS)
		{
			CHIAKI_LOGE(&log, "DiscoveryManager failed to init manual discovery service for host: %s with error %s", qPrintable(host), chiaki_error_string(err));
			delete manual_services.take(host);
			continue;
		}
		s->service_active = true;
	}
}

void DiscoveryManager::Probe(const QString &address_in, int timeout_ms)
{
	const QString address = address_in.trimmed();
	if(address.isEmpty())
	{
		QMetaObject::invokeMethod(this, [this, address]() { emit ProbeFinished(address, false, DiscoveryHost()); }, Qt::QueuedConnection);
		return;
	}

	const int probe_id = next_probe_id++;
	ProbeService *p = new ProbeService;
	p->manager = this;
	p->probe_id = probe_id;
	p->address = address;

	ChiakiDiscoveryServiceOptions options = {};
	options.ping_ms = PING_MS;
	options.ping_initial_ms = 1;
	options.hosts_max = 1;
	options.host_drop_pings = 100;
	options.cb = DiscoveryServiceHostsProbeCallback;
	options.cb_user = p;

	QByteArray host_utf8 = address.toUtf8();
	options.send_host = host_utf8.data();
	struct sockaddr_storage addr = {};
	addr.ss_family = address.contains(':') ? AF_INET6 : AF_INET;
	options.send_addr = &addr;
	options.send_addr_size = addr.ss_family == AF_INET6 ? sizeof(struct sockaddr_in6) : sizeof(struct sockaddr_in);

	ChiakiErrorCode err = chiaki_discovery_service_init(&p->service, &options, &log);
	if(err != CHIAKI_ERR_SUCCESS)
	{
		CHIAKI_LOGE(&log, "DiscoveryManager failed to init probe for %s: %s", qPrintable(address), chiaki_error_string(err));
		delete p;
		QMetaObject::invokeMethod(this, [this, address]() { emit ProbeFinished(address, false, DiscoveryHost()); }, Qt::QueuedConnection);
		return;
	}
	p->service_active = true;
	probes.insert(probe_id, p);
	CHIAKI_LOGI(&log, "Probing %s for a PlayStation console", qPrintable(address));
	QTimer::singleShot(timeout_ms, this, [this, probe_id]() { FinishProbe(probe_id, false, DiscoveryHost()); });
}

void DiscoveryManager::ProbeHostReceived(int probe_id, DiscoveryHost host)
{
	FinishProbe(probe_id, true, host);
}

void DiscoveryManager::FinishProbe(int probe_id, bool found, const DiscoveryHost &host)
{
	ProbeService *p = probes.take(probe_id);
	if(!p)
		return; // already finished (answer and timeout both arrive)
	const QString address = p->address;
	delete p; // joins the service thread; its callback only queues to us, so this cannot deadlock
	if(found)
		CHIAKI_LOGI(&log, "Probe of %s found %s (%s)", qPrintable(address), qPrintable(host.host_name), chiaki_discovery_host_state_string(host.state));
	else
		CHIAKI_LOGI(&log, "Probe of %s: no answer", qPrintable(address));
	emit ProbeFinished(address, found, host);
}

class DiscoveryManagerPrivate
{
	public:
		static void DiscoveryServiceHosts(DiscoveryManager *discovery_manager, const QList<DiscoveryHost> &hosts)
		{
			QMetaObject::invokeMethod(discovery_manager, "DiscoveryServiceHosts", Qt::ConnectionType::QueuedConnection, Q_ARG(QList<DiscoveryHost>, hosts));
		}

		// For the self-test: a console that answers, to a broadcast or at a saved address
		static void Answer(DiscoveryManager *discovery_manager, const HostMAC &mac, bool broadcast)
		{
			DiscoveryHost host = {};
			host.host_id = mac.ToString();
			host.host_addr = mac.ToString();
			if(broadcast)
			{
				DiscoveryServiceHosts(discovery_manager, { host });
				return;
			}
			ManualService *s = new ManualService;
			s->manager = discovery_manager;
			s->discovered = true;
			s->discovery_host = host;
			discovery_manager->manual_services[host.host_addr] = s;
		}

		static void DiscoveryServiceManualHost(DiscoveryManager *discovery_manager)
		{
			QMetaObject::invokeMethod(discovery_manager, &DiscoveryManager::HostsUpdated);
		}

		static void DiscoveryServiceProbeHost(DiscoveryManager *discovery_manager, int probe_id, const DiscoveryHost &host)
		{
			QMetaObject::invokeMethod(discovery_manager, "ProbeHostReceived", Qt::ConnectionType::QueuedConnection, Q_ARG(int, probe_id), Q_ARG(DiscoveryHost, host));
		}
};

static QList<DiscoveryHost> CreateHostsList(ChiakiDiscoveryHost *hosts, size_t hosts_count)
{
	QList<DiscoveryHost> hosts_list;
	hosts_list.reserve(hosts_count);

	for(size_t i=0; i<hosts_count; i++)
	{
		ChiakiDiscoveryHost *h = hosts + i;
		DiscoveryHost o = {};
		o.ps5 = chiaki_discovery_host_is_ps5(h);
		o.target = chiaki_discovery_host_system_version_target(h);
		o.state = h->state;
		o.host_request_port = h->host_request_port;
#define CONVERT_STRING(name) if(h->name) { o.name = QString::fromLocal8Bit(h->name); }
		CHIAKI_DISCOVERY_HOST_STRING_FOREACH(CONVERT_STRING)
#undef CONVERT_STRING
		hosts_list.append(o);
	}

	return hosts_list;
}

static void DiscoveryServiceHostsCallback(ChiakiDiscoveryHost *hosts, size_t hosts_count, void *user)
{
	DiscoveryManagerPrivate::DiscoveryServiceHosts(reinterpret_cast<DiscoveryManager *>(user), CreateHostsList(hosts, hosts_count));
}

static void DiscoveryServiceHostsManualCallback(ChiakiDiscoveryHost *hosts, size_t hosts_count, void *user)
{
	ManualService *s = reinterpret_cast<ManualService *>(user);
	s->discovered = hosts_count;
	if(s->discovered)
		s->discovery_host = CreateHostsList(hosts, hosts_count).at(0);
	DiscoveryManagerPrivate::DiscoveryServiceManualHost(s->manager);
}

static void DiscoveryServiceHostsProbeCallback(ChiakiDiscoveryHost *hosts, size_t hosts_count, void *user)
{
	if(!hosts_count)
		return;
	ProbeService *p = reinterpret_cast<ProbeService *>(user);
	DiscoveryManagerPrivate::DiscoveryServiceProbeHost(p->manager, p->probe_id, CreateHostsList(hosts, hosts_count).at(0));
}

bool DiscoverySelfTest()
{
	bool all = true;
	auto report = [&all](const char *name, bool ok) {
		all = all && ok;
		CHIAKI_LOGI(NULL, "Discovery selftest %s: %s", name, ok ? "PASS" : "FAIL");
	};

	// What both searches of one address leave when their service could not start. A crash is the failure here.
	delete new ManualService;
	delete new ProbeService;
	report("a service that never started is removed", true);

#ifdef _WIN32
	// Windows has no sockets before chiaki_lib_init, which the self-tests do not call, so nothing is sent and every
	// search fails to start
	chiaki_socket_t sock = socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
	report("no sockets", CHIAKI_SOCKET_IS_INVALID(sock));
	if(!CHIAKI_SOCKET_IS_INVALID(sock))
	{
		CHIAKI_SOCKET_CLOSE(sock);
		return false;
	}
	DiscoveryManager manager;
	const uint8_t mac_home[6] = { 1, 2, 3, 4, 5, 6 }, mac_away[6] = { 1, 2, 3, 4, 5, 7 };
	const HostMAC home(mac_home), away(mac_away);
	DiscoveryManagerPrivate::Answer(&manager, home, true);
	DiscoveryManagerPrivate::Answer(&manager, away, false);
	QCoreApplication::processEvents();
	report("only an answer to a broadcast counts as at home", manager.GetHosts().size() == 2
		&& manager.AnsweredBroadcast(home) && !manager.AnsweredBroadcast(away));
	DiscoveryManagerPrivate::DiscoveryServiceHosts(&manager, {});
	QCoreApplication::processEvents();
	report("still at home when an answer is missing", manager.GetHosts().size() == 1 && manager.AnsweredBroadcast(home));
	{
		DiscoveryManager woken;
		DiscoveryManagerPrivate::Answer(&woken, home, true);
		QCoreApplication::processEvents();
		woken.WokeUp();
		const bool in_list = woken.AnsweredBroadcast(home);
		DiscoveryManagerPrivate::DiscoveryServiceHosts(&woken, {});
		QCoreApplication::processEvents();
		report("not at home when the PC wakes up elsewhere", in_list && !woken.AnsweredBroadcast(home));
	}
	{
		const uint64_t MIN = 60 * 1000;
		BroadcastAnswers a;
		a.Heard(home, 5 * MIN);
		report("not at home a minute later", a.Recent(home, 6 * MIN - 1) && !a.Recent(home, 6 * MIN + 1) && !a.Recent(away, 5 * MIN));
		a.SearchOff(5 * MIN + 10000); // a stream of an hour
		report("still at home after a stream", a.Recent(home, 65 * MIN));
		a.SearchOn(65 * MIN);
		report("the search after a stream decides", a.Recent(home, 65 * MIN + 49000) && !a.Recent(home, 65 * MIN + 51000));
	}
	int answers = 0;
	bool found = false;
	QObject::connect(&manager, &DiscoveryManager::ProbeFinished, [&](const QString &, bool probe_found, const DiscoveryHost &) {
		answers++;
		found = found || probe_found;
	});
	manager.Probe(QStringLiteral("127.0.0.1"), 0);
	QCoreApplication::processEvents();
	report("a search that cannot start ends without a console", answers == 1 && !found);
#endif
	return all;
}
