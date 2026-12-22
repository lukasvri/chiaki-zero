// SPDX-License-Identifier: LicenseRef-AGPL-3.0-only-OpenSSL

#include "networkwatch.h"
#include "settings.h"

#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLoggingCategory>
#include <QRegularExpression>

#include <algorithm>

#include <chiaki/launchspec.h>

#ifdef Q_OS_WIN
#include <winsock2.h>
#include <ws2tcpip.h>
#include <windows.h>
#include <iphlpapi.h>
#include <icmpapi.h>
#include <wlanapi.h>

#include <QDeadlineTimer>
#include <QElapsedTimer>
#include <QFile>
#include <QHostInfo>
#include <QProcess>
#include <QSemaphore>
#include <QThread>

#include <atomic>
#include <memory>
#include <type_traits>
#endif

Q_DECLARE_LOGGING_CATEGORY(chiakiGui)

QString RouterRttText(std::vector<int> rtts, int lost)
{
	std::sort(rtts.begin(), rtts.end());
	const size_t n = rtts.size();
	// The same ranks as in PipelineStats
	const auto at = [&rtts, n](size_t rank) { return n ? QString::number(rtts[std::min(rank, n - 1)]) : QStringLiteral("-"); };
	return QStringLiteral("p50=%1 p95=%2 max=%3 lost=%4 n=%5")
		.arg(at(n / 2), at(static_cast<size_t>(n * 0.95)), at(n)).arg(lost).arg(n + lost);
}

const NetAdapter *OuterAdapter(const std::vector<NetAdapter> &adapters, quint32 best_index)
{
	for(const NetAdapter &a : adapters)
		if(a.index == best_index && a.link != NetAdapter::Tunnel)
			return a.gateway ? &a : nullptr;
	const NetAdapter *found = nullptr;
	for(const NetAdapter &a : adapters)
		if(a.link != NetAdapter::Tunnel && a.gateway && (!found || a.metric < found->metric))
			found = &a;
	return found;
}

QString TailscalePath::Text() const
{
	switch(kind)
	{
		case Direct: return QStringLiteral("direct");
		case Relay: return QStringLiteral("relay %1").arg(relay);
		case Unknown: break;
	}
	return QStringLiteral("unknown");
}

TailscalePath TailscalePathTo(const QByteArray &status_json, const QHostAddress &console)
{
	const QJsonObject peers = QJsonDocument::fromJson(status_json).object().value(QStringLiteral("Peer")).toObject();
	// The longest route that covers the console wins, as in the routing table; a device's own address is the longest.
	QJsonObject peer;
	int best = 0;
	for(const QJsonValue &value : peers)
	{
		const QJsonObject p = value.toObject();
		for(const char *key : { "TailscaleIPs", "AllowedIPs", "PrimaryRoutes" })
		{
			const QJsonArray routes = p.value(QLatin1String(key)).toArray();
			for(const QJsonValue &route : routes)
			{
				QString text = route.toString();
				if(!text.contains(QLatin1Char('/')) && !text.isEmpty())
					text += text.contains(QLatin1Char(':')) ? QStringLiteral("/128") : QStringLiteral("/32");
				const auto subnet = QHostAddress::parseSubnet(text);
				// Length 0 is an exit node, which every device that offers to be one lists
				if(subnet.second > best && console.isInSubnet(subnet))
				{
					best = subnet.second;
					peer = p;
				}
			}
		}
	}
	// The same order as in Tailscale's own text output (cmd/tailscale/cli/status.go)
	TailscalePath path;
	if(!peer.value(QStringLiteral("CurAddr")).toString().isEmpty())
		path.kind = TailscalePath::Direct;
	else if(!peer.value(QStringLiteral("PeerRelay")).toString().isEmpty())
	{
		path.kind = TailscalePath::Relay;
		path.relay = QStringLiteral("peer");
	}
	else if(peer.value(QStringLiteral("Active")).toBool() && !peer.value(QStringLiteral("Relay")).toString().isEmpty())
	{
		// Set for every device as the place it would be reached through, so it says something only while in use
		static const QRegularExpression code(QStringLiteral("^[a-z0-9-]{1,12}$"));
		path.kind = TailscalePath::Relay;
		path.relay = peer.value(QStringLiteral("Relay")).toString();
		if(!code.match(path.relay).hasMatch())
			path.relay = QStringLiteral("?");
	}
	return path;
}

bool NetworkWatchSelfTest()
{
	bool all = true;
	const auto report = [&all](const char *name, const QString &got, const QString &want) {
		if(got == want)
			return;
		all = false;
		qCWarning(chiakiGui).noquote() << "Network watch selftest FAIL:" << name << "->" << got << "want" << want;
	};

	std::vector<int> spikes(100, 4);
	std::fill(spikes.begin(), spikes.begin() + 6, 40);
	spikes[50] = 120;
	report("rtt with spikes", RouterRttText(spikes, 2), QStringLiteral("p50=4 p95=40 max=120 lost=2 n=102"));
	report("rtt of one ping", RouterRttText({ 7 }, 0), QStringLiteral("p50=7 p95=7 max=7 lost=0 n=1"));
	report("rtt without answers", RouterRttText({}, 10), QStringLiteral("p50=- p95=- max=- lost=10 n=10"));

	const auto outer = [](const std::vector<NetAdapter> &adapters, quint32 best) {
		const NetAdapter *a = OuterAdapter(adapters, best);
		return a ? QString::number(a->index) : QStringLiteral("none");
	};
	const NetAdapter wifi { 7, NetAdapter::Wifi, 35, 1 }, cable { 5, NetAdapter::Cable, 25, 2 }, tunnel { 29, NetAdapter::Tunnel, 5, 0 },
		full_tunnel { 30, NetAdapter::Tunnel, 5, 3 }, console_cable { 8, NetAdapter::Cable, 20, 0 };
	report("adapter Windows uses, also with a better metric elsewhere", outer({ cable, wifi }, 7), QStringLiteral("7"));
	report("under a tunnel", outer({ tunnel, wifi, cable }, 29), QStringLiteral("5"));
	report("under a tunnel that has a gateway", outer({ full_tunnel, wifi }, 30), QStringLiteral("7"));
	report("no route", outer({ wifi }, 0), QStringLiteral("7"));
	report("console on a cable of its own", outer({ console_cable, wifi }, 8), QStringLiteral("none"));
	report("under a tunnel, cable without router", outer({ tunnel, console_cable, wifi }, 29), QStringLiteral("7"));
	report("no adapters", outer({}, 7), QStringLiteral("none"));

	// Made-up network: a phone, a console with Tailscale's own address, a home server with a subnet route, an exit node
	const QByteArray status = R"({ "Version": "1.0", "BackendState": "Running", "Self": { "TailscaleIPs": ["100.64.0.1"] }, "Peer": {
		"a": { "TailscaleIPs": ["100.64.0.2", "fd7a:115c:a1e0::2"], "AllowedIPs": ["100.64.0.2/32", "fd7a:115c:a1e0::2/128"],
			"CurAddr": "192.0.2.2:41641", "Relay": "aaa", "Active": true },
		"b": { "TailscaleIPs": ["100.64.0.3"], "AllowedIPs": ["100.64.0.3/32", "10.1.0.0/16", "10.1.2.0/24"],
			"PrimaryRoutes": ["10.1.0.0/16", "10.1.2.0/24"], "CurAddr": "", "Relay": "bbb", "Active": true },
		"c": { "TailscaleIPs": ["100.64.0.4"], "AllowedIPs": ["100.64.0.4/32", "0.0.0.0/0", "10.0.0.0/8"],
			"CurAddr": "192.0.2.4:41641", "Relay": "ccc", "Active": true, "ExitNodeOption": true },
		"d": { "TailscaleIPs": ["100.64.0.5"], "CurAddr": "", "Relay": "ddd", "Active": false },
		"e": { "TailscaleIPs": ["100.64.0.6"], "CurAddr": "", "PeerRelay": "192.0.2.6:7777:vni:1", "Relay": "eee", "Active": true },
		"f": { "TailscaleIPs": ["100.64.0.7"], "CurAddr": "", "Relay": "living room 192.0.2.9", "Active": true } } })";
	const QString direct = QStringLiteral("direct"), unknown = QStringLiteral("unknown");
	const struct { const char *name; QByteArray json; const char *console; QString want; } paths[] = {
		{ "direct", status, "100.64.0.2", direct },
		{ "direct, IPv6", status, "fd7a:115c:a1e0::2", direct },
		{ "relay, subnet route", status, "10.1.2.9", QStringLiteral("relay bbb") },
		{ "direct, wider subnet route", status, "10.9.0.1", direct },
		{ "only the exit node route covers it", status, "192.168.1.5", unknown },
		{ "peer at rest", status, "100.64.0.5", unknown },
		{ "relay through another device", status, "100.64.0.6", QStringLiteral("relay peer") },
		{ "only a code is logged as the region", status, "100.64.0.7", QStringLiteral("relay ?") },
		{ "nobody has the address", status, "100.64.0.99", unknown },
		{ "stopped", R"({ "BackendState": "Stopped", "Peer": null })", "100.64.0.2", unknown },
		{ "old version without most fields", R"({ "Peer": { "a": { "TailAddr": "100.64.0.2" } } })", "100.64.0.2", unknown },
		{ "not the types it should be", R"({ "Peer": { "a": 1, "b": { "TailscaleIPs": "x", "AllowedIPs": [3, "y/z"] } } })", "100.64.0.2", unknown },
		{ "cut off", status.left(200), "100.64.0.2", unknown },
		{ "no output", QByteArray(), "100.64.0.2", unknown },
	};
	for(const auto &p : paths)
		report(p.name, TailscalePathTo(p.json, QHostAddress(QString::fromLatin1(p.console))).Text(), p.want);

	qCInfo(chiakiGui) << "Network watch selftest:" << (all ? "PASS" : "FAIL");
	return all;
}
#ifdef Q_OS_WIN

static const int ping_interval_ms = 200;
// Windows counts this in half seconds, so in truth 300 to 500 ms. Also about the longest that the end of the app may
// have to wait for the thread.
static const int ping_timeout_ms = 500;
static const int log_interval_ms = 5000;
static const int link_interval_ms = 30000;  // Wi-Fi mode and router are looked up again, the network may have changed
static const int route_first_ms = 10000;    // Tailscale starts through a relay and goes direct within seconds
static const int route_interval_ms = 30000;
static const int route_timeout_ms = 3000;

// Wi-Fi without scans for other networks while one object of this exists and Ask() was called. A scan leaves the
// channel, and packets wait meanwhile. Moonlight asks for the streaming mode too, but leaves the scans alone
// (enterLowLatencyMode in moonlight-common-c).
// Windows keeps both modes per client ("enabled if at least one client enables it") and only while the adapter stays
// connected, so closing the handle ends them and a new connection needs them again.
// Never ask for the current connection, networks or a scan here: that needs the location permission, and Windows 11
// shows the player a prompt for it.
class WifiStreamingMode
{
	public:
		~WifiStreamingMode()
		{
			if(handle)
				close_handle(handle, nullptr);
		}

		QString Ask()
		{
			if(!handle && !Open())
				return QStringLiteral("no Wi-Fi service on this PC");
			WLAN_INTERFACE_INFO_LIST *list = nullptr;
			DWORD error = enum_interfaces(handle, nullptr, &list);
			if(error != ERROR_SUCCESS)
				return QStringLiteral("could not list the Wi-Fi adapters (error %1)").arg(error);
			QStringList results;
			for(DWORD i = 0; i < list->dwNumberOfItems; i++)
			{
				if(list->InterfaceInfo[i].isState != wlan_interface_state_connected)
					continue;
				const GUID &guid = list->InterfaceInfo[i].InterfaceGuid;
				const DWORD media = Set(guid, wlan_intf_opcode_media_streaming_mode, TRUE);
				const DWORD scan = Set(guid, wlan_intf_opcode_background_scan_enabled, FALSE);
				results << QStringLiteral("streaming mode %1, background scans %2")
					.arg(media == ERROR_SUCCESS ? QStringLiteral("on") : QStringLiteral("refused (error %1)").arg(media),
						scan == ERROR_SUCCESS ? QStringLiteral("off") : QStringLiteral("still on (error %1)").arg(scan));
			}
			free_memory(list);
			return results.isEmpty() ? QStringLiteral("no Wi-Fi connected") : results.join(QStringLiteral("; "));
		}

	private:
		HANDLE handle = nullptr;
		decltype(&WlanOpenHandle) open_handle = nullptr;
		decltype(&WlanCloseHandle) close_handle = nullptr;
		decltype(&WlanEnumInterfaces) enum_interfaces = nullptr;
		decltype(&WlanSetInterface) set_interface = nullptr;
		decltype(&WlanFreeMemory) free_memory = nullptr;

		bool Open()
		{
			// Not linked: some editions of Windows come without this DLL, and the app has to start there too
			static const HMODULE dll = LoadLibraryExW(L"wlanapi.dll", nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32);
			if(!dll)
				return false;
			const auto find = [](auto &function, const char *name) {
				function = reinterpret_cast<std::decay_t<decltype(function)>>(reinterpret_cast<void *>(GetProcAddress(dll, name)));
				return function != nullptr;
			};
			if(!find(open_handle, "WlanOpenHandle") || !find(close_handle, "WlanCloseHandle")
				|| !find(enum_interfaces, "WlanEnumInterfaces") || !find(set_interface, "WlanSetInterface")
				|| !find(free_memory, "WlanFreeMemory"))
				return false;
			DWORD version = 0;
			if(open_handle(2, nullptr, &version, &handle) != ERROR_SUCCESS)
				handle = nullptr;
			return handle != nullptr;
		}

		DWORD Set(const GUID &guid, WLAN_INTF_OPCODE opcode, BOOL value)
		{
			return set_interface(handle, &guid, opcode, sizeof(value), &value, nullptr);
		}
};

// The adapter Windows would send packets for destination through, from the routing table (nothing is sent)
static quint32 BestInterface(const QHostAddress &destination)
{
	sockaddr_storage storage = {};
	if(destination.protocol() == QAbstractSocket::IPv6Protocol)
	{
		auto *in6 = reinterpret_cast<sockaddr_in6 *>(&storage);
		const Q_IPV6ADDR bytes = destination.toIPv6Address();
		in6->sin6_family = AF_INET6;
		memcpy(&in6->sin6_addr, &bytes, sizeof(bytes));
	}
	else
	{
		auto *in = reinterpret_cast<sockaddr_in *>(&storage);
		in->sin_family = AF_INET;
		in->sin_addr.s_addr = htonl(destination.toIPv4Address());
	}
	DWORD index = 0;
	return GetBestInterfaceEx(reinterpret_cast<sockaddr *>(&storage), &index) == NO_ERROR ? index : 0;
}

static std::vector<NetAdapter> NetAdapters()
{
	std::vector<NetAdapter> adapters;
	ULONG size = 32 * 1024;
	std::vector<unsigned char> buf;
	ULONG ret = ERROR_BUFFER_OVERFLOW;
	for(int attempt = 0; attempt < 3 && ret == ERROR_BUFFER_OVERFLOW; attempt++)
	{
		buf.resize(size);
		ret = GetAdaptersAddresses(AF_UNSPEC, GAA_FLAG_INCLUDE_GATEWAYS | GAA_FLAG_SKIP_ANYCAST | GAA_FLAG_SKIP_MULTICAST
			| GAA_FLAG_SKIP_DNS_SERVER, nullptr, reinterpret_cast<IP_ADAPTER_ADDRESSES *>(buf.data()), &size);
	}
	if(ret != NO_ERROR)
		return adapters;
	for(auto *a = reinterpret_cast<IP_ADAPTER_ADDRESSES *>(buf.data()); a; a = a->Next)
	{
		if(a->OperStatus != IfOperStatusUp)
			continue;
		NetAdapter adapter;
		adapter.index = a->IfIndex ? a->IfIndex : a->Ipv6IfIndex;
		switch(a->IfType)
		{
			case IF_TYPE_IEEE80211: adapter.link = NetAdapter::Wifi; break;
			case IF_TYPE_ETHERNET_CSMACD: adapter.link = NetAdapter::Cable; break;
			case IF_TYPE_WWANPP:
			case IF_TYPE_WWANPP2: adapter.link = NetAdapter::Mobile; break;
			default: break;
		}
		adapter.metric = a->Ipv4Metric;
		for(auto *g = a->FirstGatewayAddress; g && !adapter.gateway; g = g->Next)
			if(g->Address.lpSockaddr->sa_family == AF_INET)
				adapter.gateway = reinterpret_cast<sockaddr_in *>(g->Address.lpSockaddr)->sin_addr.s_addr;
		adapters.push_back(adapter);
	}
	return adapters;
}

static QString LinkName(NetAdapter::Link link)
{
	switch(link)
	{
		case NetAdapter::Wifi: return QStringLiteral("wifi");
		case NetAdapter::Cable: return QStringLiteral("cable");
		case NetAdapter::Mobile: return QStringLiteral("mobile");
		case NetAdapter::Tunnel: break;
	}
	return QStringLiteral("tunnel");
}

class NetworkWatchThread : public QThread
{
	public:
		NetworkWatchThread(NetworkWatch *watch, const QString &host, bool wifi_mode, bool diagnosis)
			: QThread(watch), watch(watch), host(host), wifi_mode(wifi_mode), diagnosis(diagnosis) {}

		void Stop()
		{
			stopping.store(true);
			wake.release();
		}

	protected:
		void run() override;

	private:
		NetworkWatch *const watch;
		const QString host;
		const bool wifi_mode, diagnosis;
		std::atomic<bool> stopping { false };
		QSemaphore wake;

		QHostAddress console;    // null when it is reached over PSN
		bool tailscale = false;
		std::unique_ptr<QProcess> status; // tailscale.exe while its answer is awaited
		QDeadlineTimer status_deadline;
		QString route_logged;
		int relay_checks = 0;    // in a row
		bool relay_told = false;

		void Log(const QString &line)
		{
			if(!stopping.load())
				qCInfo(chiakiGui).noquote() << line;
		}
		void Wait(qint64 ms);
		bool StartStatus();
		void CheckStatus();
		void StopStatus();
		void RouteFound(const TailscalePath &path, const QString &why_unknown);
};

void NetworkWatchThread::run()
{
	WifiStreamingMode wifi;
	QString wifi_logged;
	bool no_router_logged = false;

	if(diagnosis && !host.isEmpty())
	{
		console.setAddress(QString(host).remove(QLatin1Char('[')).remove(QLatin1Char(']')));
		if(console.isNull()) // a name: the stream has just looked it up, so Windows knows the answer
		{
			const auto addresses = QHostInfo::fromName(host).addresses();
			if(!addresses.isEmpty())
				console = addresses.first();
		}
		const QString address = console.toString();
		tailscale = !console.isNull()
			&& Settings::RouteKind(address, Settings::RouteSource(address)) == QLatin1String("tailscale");
	}
	// Tailscale and PSN leave for the internet: any public address finds that way
	const QHostAddress outer_destination = tailscale || console.isNull() ? QHostAddress(0x01010101u) : console;

	const HANDLE icmp = diagnosis ? IcmpCreateFile() : INVALID_HANDLE_VALUE;
	NetAdapter outer;
	std::vector<int> rtts;
	int lost = 0;
	QElapsedTimer clock;
	clock.start();
	qint64 next_link = 0, next_ping = 0, next_log = log_interval_ms, next_route = route_first_ms;
	while(!stopping.load())
	{
		if(clock.elapsed() >= next_link)
		{
			next_link = clock.elapsed() + link_interval_ms;
			if(wifi_mode)
			{
				const QString result = wifi.Ask();
				if(result != wifi_logged)
					Log(QStringLiteral("[wifi] %1").arg(result));
				wifi_logged = result;
			}
			if(diagnosis)
			{
				const std::vector<NetAdapter> adapters = NetAdapters();
				const NetAdapter *found = OuterAdapter(adapters, BestInterface(outer_destination));
				outer = found ? *found : NetAdapter();
				if(!outer.gateway && !no_router_logged)
					Log(QStringLiteral("[wifi] router_rtt_ms not measured: no router on the network of the stream"));
				no_router_logged = !outer.gateway;
			}
		}
		if(icmp != INVALID_HANDLE_VALUE && outer.gateway)
		{
			char data[8] = {};
			alignas(ICMP_ECHO_REPLY) char reply[sizeof(ICMP_ECHO_REPLY) + sizeof(data) + 8 + 16]; // 8 for an ICMP error, 16 for IO_STATUS_BLOCK
			const auto *echo = reinterpret_cast<const ICMP_ECHO_REPLY *>(reply);
			if(IcmpSendEcho(icmp, outer.gateway, data, sizeof(data), nullptr, reply, sizeof(reply), ping_timeout_ms)
				&& echo->Status == IP_SUCCESS)
				rtts.push_back(static_cast<int>(echo->RoundTripTime)); // measured by Windows, not by this slow thread
			else
				lost++;
		}
		if(diagnosis && clock.elapsed() >= next_log)
		{
			next_log = clock.elapsed() + log_interval_ms; // not one line per missed window after a sleep
			if(!rtts.empty() || lost)
				Log(QStringLiteral("[wifi] router_rtt_ms %1 link=%2").arg(RouterRttText(std::move(rtts), lost),
					LinkName(outer.link)));
			rtts.clear(); // also valid after the move
			lost = 0;
		}
		if(status)
			CheckStatus();
		else if(tailscale && clock.elapsed() >= next_route)
		{
			next_route = clock.elapsed() + route_interval_ms;
			tailscale = StartStatus();
		}
		// After a slow answer the next ping goes out at once, but missed ones are not made up for
		next_ping = std::max(next_ping + ping_interval_ms, clock.elapsed());
		Wait(diagnosis ? next_ping - clock.elapsed() : next_link - clock.elapsed());
	}

	if(icmp != INVALID_HANDLE_VALUE)
		IcmpCloseHandle(icmp);
	StopStatus();
}

void NetworkWatchThread::StopStatus()
{
	if(status && status->state() != QProcess::NotRunning)
	{
		status->kill();
		status->waitForFinished(ping_timeout_ms);
	}
	status.reset();
}

void NetworkWatchThread::Wait(qint64 ms)
{
	const QDeadlineTimer until(std::max<qint64>(ms, 0));
	if(status) // also empties the pipe, or a long answer would never end
		status->waitForFinished(static_cast<int>(until.remainingTime()));
	(void)wake.tryAcquire(1, static_cast<int>(until.remainingTime()));
}

bool NetworkWatchThread::StartStatus()
{
	const QString program = qEnvironmentVariable("ProgramFiles") + QStringLiteral("/Tailscale/tailscale.exe");
	if(!QFile::exists(program))
	{
		RouteFound({}, QStringLiteral("no tailscale.exe"));
		return false;
	}
	status = std::make_unique<QProcess>();
	status->setCreateProcessArgumentsModifier([](QProcess::CreateProcessArguments *args) {
		args->flags |= CREATE_NO_WINDOW | BELOW_NORMAL_PRIORITY_CLASS;
	});
	status->setStandardInputFile(QProcess::nullDevice());
	status->setStandardErrorFile(QProcess::nullDevice());
	status->start(program, { QStringLiteral("status"), QStringLiteral("--json") });
	status_deadline.setRemainingTime(route_timeout_ms);
	return true;
}

void NetworkWatchThread::CheckStatus()
{
	if(status->state() != QProcess::NotRunning)
	{
		if(!status_deadline.hasExpired())
			return;
	}
	// Not "no error": waiting in short steps leaves Timedout behind
	else if(status->error() != QProcess::FailedToStart && status->exitStatus() == QProcess::NormalExit && status->exitCode() == 0)
	{
		const TailscalePath path = TailscalePathTo(status->readAllStandardOutput(), console);
		status.reset();
		RouteFound(path, QStringLiteral("console not in use in its status"));
		return;
	}
	StopStatus();
	RouteFound({}, QStringLiteral("tailscale.exe did not answer"));
}

void NetworkWatchThread::RouteFound(const TailscalePath &path, const QString &why_unknown)
{
	QString text = path.Text();
	if(path.kind == TailscalePath::Unknown)
		text += QStringLiteral(" (%1)").arg(why_unknown);
	if(text != route_logged)
		Log(QStringLiteral("[route] tailscale %1").arg(text));
	route_logged = text;

	// Two checks in a row: right after the start the direct way may just not have been found yet
	relay_checks = path.kind == TailscalePath::Relay ? relay_checks + 1 : 0;
	if(relay_checks < 2 || relay_told)
		return;
	relay_told = true;
	QMetaObject::invokeMethod(watch, [this, watch = watch]() {
		if(watch->thread != this)
			return;
		qCInfo(chiakiGui) << "[route] telling the player about the relay";
		emit watch->relayed();
	}, Qt::QueuedConnection);
}

NetworkWatch::~NetworkWatch()
{
	stop();
	const auto threads = findChildren<QThread *>(Qt::FindDirectChildrenOnly);
	for(QThread *t : threads)
		if(!t->wait(1000)) // stuck in Windows: it ends with the process
			t->setParent(nullptr);
}

void NetworkWatch::start(const QString &host)
{
	stop();
	const auto wanted = [](const char *name) {
		const char *value = chiaki_exp_get(name);
		return !value || QByteArray(value) != "0";
	};
	const bool wifi_mode = wanted("CHIAKI_EXP_WIFI_MODE"), diagnosis = wanted("CHIAKI_EXP_NET_WATCH");
	if(!wifi_mode)
		qCInfo(chiakiGui) << "[wifi] streaming mode not asked for (CHIAKI_EXP_WIFI_MODE=0)";
	if(!wifi_mode && !diagnosis)
		return;
	thread = new NetworkWatchThread(this, host, wifi_mode, diagnosis);
	connect(thread, &QThread::finished, thread, &QObject::deleteLater);
	thread->start(QThread::LowPriority);
}

void NetworkWatch::stop()
{
	if(thread)
		thread->Stop();
	thread = nullptr; // deletes itself when it is done
}

#else

NetworkWatch::~NetworkWatch() {}
void NetworkWatch::start(const QString &) {}
void NetworkWatch::stop() {}

#endif
