// SPDX-License-Identifier: LicenseRef-AGPL-3.0-only-OpenSSL

// What the network under a stream does (Windows; nothing happens elsewhere).
//
// While a stream runs it asks Windows for the Wi-Fi mode meant for streaming (no scans for other networks, which
// can hold back packets), and writes down where packets that arrive in bursts were held up:
//   "[wifi] router_rtt_ms ..."  round trip to the router next to this PC. High: the Wi-Fi here. Low while the
//                               picture still comes in bursts: something beyond the router.
//   "[route] tailscale ..."     whether Tailscale reaches the console directly or through a relay.
// All of it runs on a low-priority thread of its own. start() and stop() are for the GUI thread and never wait.
#pragma once

#include <QByteArray>
#include <QHostAddress>
#include <QObject>
#include <QString>

#include <vector>

class NetworkWatchThread;

class NetworkWatch : public QObject
{
	Q_OBJECT

public:
	using QObject::QObject;
	~NetworkWatch() override; // waits for the thread, at most about as long as one ping

	// host as the stream was started with; empty when the console is reached over PSN
	void start(const QString &host);
	void stop();

signals:
	// Tailscale has sent the stream through a relay for a while. At most once per start().
	void relayed();

private:
	NetworkWatchThread *thread = nullptr;
	friend class NetworkWatchThread;
};

// The decisions, apart from Windows so that NetworkWatchSelfTest can check them

// "p50= p95= max= lost= n=" of one window. n counts every ping, answered (round trips in ms) or lost.
QString RouterRttText(std::vector<int> rtts, int lost);

struct NetAdapter
{
	quint32 index = 0;
	enum Link { Tunnel, Wifi, Cable, Mobile } link = Tunnel; // Tunnel: anything that is not a network of its own
	quint32 metric = 0;    // lower is preferred
	quint32 gateway = 0;   // IPv4 as in in_addr, 0 = none
};
// The adapter whose router the packets of the stream meet first. best_index is the one Windows would send them
// through; when that is a tunnel, the tunnel itself leaves over the preferred physical adapter. nullptr: no router.
const NetAdapter *OuterAdapter(const std::vector<NetAdapter> &adapters, quint32 best_index);

struct TailscalePath
{
	enum Kind { Unknown, Direct, Relay } kind = Unknown;
	QString relay; // region code, or "peer" for a relay that is a device of the same Tailscale network
	QString Text() const; // for the log, without addresses or names
};
// How `tailscale status --json` says the console is reached, by its own address or by a subnet route.
TailscalePath TailscalePathTo(const QByteArray &status_json, const QHostAddress &console);

// Runs in chiaki.exe --test-stream-profiles
bool NetworkWatchSelfTest();
