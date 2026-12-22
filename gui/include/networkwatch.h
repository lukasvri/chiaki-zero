// SPDX-License-Identifier: LicenseRef-AGPL-3.0-only-OpenSSL

// What the network under a stream does (Windows; nothing happens elsewhere).
//
// While a stream runs it asks Windows for the Wi-Fi mode meant for streaming, and writes down where packets that
// arrive in bursts were held up:
//   "[wifi] router_rtt_ms ..."  round trip to the router next to this PC. High: the Wi-Fi here. Low while the
//                               picture still comes in bursts: something beyond the router.
// All of it runs on a low-priority thread of its own. start() and stop() are for the GUI thread and never wait.
#pragma once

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

private:
	NetworkWatchThread *thread = nullptr;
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

// Runs in chiaki.exe --test-stream-profiles
bool NetworkWatchSelfTest();
