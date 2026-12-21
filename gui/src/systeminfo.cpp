#include "systeminfo.h"

#include <QGuiApplication>
#include <QScreen>
#include <QWindow>

#ifdef Q_OS_WIN
#include <winsock2.h>
#include <ws2tcpip.h>
#include <iphlpapi.h>
#include <dxgi.h>
#include <vector>
#endif

QString GpuVendorFromId(quint32 vendor_id)
{
	switch (vendor_id) {
	case 0: return QString();
	case 0x8086: return QStringLiteral("intel");
	case 0x10de: return QStringLiteral("nvidia");
	case 0x1002:
	case 0x1022: return QStringLiteral("amd");
	case 0x106b: return QStringLiteral("apple");
	default: return QStringLiteral("other");
	}
}

#ifdef Q_OS_WIN
// DXGI adapter 0: the GPU Windows presents with by default (the OpenGL renderer uses it too).
static void DxgiAdapter0(quint32 *vendor, QString *name)
{
	IDXGIFactory1 *factory = nullptr;
	if (FAILED(CreateDXGIFactory1(__uuidof(IDXGIFactory1), reinterpret_cast<void **>(&factory))))
		return;
	IDXGIAdapter1 *adapter = nullptr;
	if (SUCCEEDED(factory->EnumAdapters1(0, &adapter))) {
		DXGI_ADAPTER_DESC1 desc;
		if (SUCCEEDED(adapter->GetDesc1(&desc))) {
			*vendor = desc.VendorId;
			*name = QString::fromWCharArray(desc.Description).trimmed();
		}
		adapter->Release();
	}
	factory->Release();
}

// The physical link this PC reaches the internet through. The route to a public address is only
// looked up in the routing table (nothing is sent). A Tailscale subnet route covers the console's LAN,
// not the internet, so this finds the Wi-Fi or Ethernet adapter underneath the tunnel.
static QString ClientLink()
{
	sockaddr_in dst = {};
	dst.sin_family = AF_INET;
	dst.sin_addr.s_addr = htonl(0x01010101); // 1.1.1.1, routing-table lookup only
	DWORD if_index = 0;
	if (GetBestInterfaceEx(reinterpret_cast<sockaddr *>(&dst), &if_index) != NO_ERROR)
		return QString();
	ULONG size = 32 * 1024;
	std::vector<unsigned char> buf;
	ULONG ret = ERROR_BUFFER_OVERFLOW;
	for (int attempt = 0; attempt < 3 && ret == ERROR_BUFFER_OVERFLOW; ++attempt) {
		buf.resize(size);
		ret = GetAdaptersAddresses(AF_UNSPEC, GAA_FLAG_SKIP_ANYCAST | GAA_FLAG_SKIP_MULTICAST | GAA_FLAG_SKIP_DNS_SERVER,
		                           nullptr, reinterpret_cast<IP_ADAPTER_ADDRESSES *>(buf.data()), &size);
	}
	if (ret != NO_ERROR)
		return QString();
	for (auto *a = reinterpret_cast<IP_ADAPTER_ADDRESSES *>(buf.data()); a; a = a->Next) {
		if (a->IfIndex != if_index)
			continue;
		if (a->IfType == IF_TYPE_IEEE80211)
			return QStringLiteral("wifi");
		if (a->IfType == IF_TYPE_ETHERNET_CSMACD)
			return QStringLiteral("wired");
		return QStringLiteral("other");
	}
	return QString();
}
#endif

QVariantMap DetectSystemInfo(QWindow *window, quint32 vk_vendor, const QString &vk_name)
{
	QVariantMap m;
#if defined(Q_OS_WIN)
	m[QStringLiteral("os")] = QStringLiteral("windows");
#elif defined(Q_OS_MACOS)
	m[QStringLiteral("os")] = QStringLiteral("osx");
#elif defined(Q_OS_LINUX)
	m[QStringLiteral("os")] = QStringLiteral("linux");
#else
	m[QStringLiteral("os")] = QStringLiteral("other");
#endif
	m[QStringLiteral("steamDeck")] = qEnvironmentVariable("XDG_CURRENT_DESKTOP").compare(QLatin1String("gamescope"), Qt::CaseInsensitive) == 0
		|| qEnvironmentVariableIsSet("SteamDeck");

	quint32 vendor = vk_vendor;
	QString gpu_name = vk_name.trimmed();
#ifdef Q_OS_WIN
	if (!vendor) {
		quint32 dxgi_vendor = 0;
		QString dxgi_name;
		DxgiAdapter0(&dxgi_vendor, &dxgi_name);
		vendor = dxgi_vendor;
		gpu_name = dxgi_name;
	}
	m[QStringLiteral("link")] = ClientLink();
#else
	m[QStringLiteral("link")] = QString();
#endif
	QString vendor_key = GpuVendorFromId(vendor);
#ifdef Q_OS_MACOS
	if (vendor_key.isEmpty())
		vendor_key = QStringLiteral("apple");
#endif
	m[QStringLiteral("gpuVendor")] = vendor_key;
	m[QStringLiteral("gpuName")] = gpu_name;

	QScreen *screen = window ? window->screen() : nullptr;
	if (!screen)
		screen = QGuiApplication::primaryScreen();
	if (screen) {
		const qreal dpr = screen->devicePixelRatio();
		const QSize size = screen->geometry().size();
		m[QStringLiteral("displayWidth")] = qRound(size.width() * dpr);
		m[QStringLiteral("displayHeight")] = qRound(size.height() * dpr);
		m[QStringLiteral("displayHz")] = qRound(screen->refreshRate());
	} else {
		m[QStringLiteral("displayWidth")] = 0;
		m[QStringLiteral("displayHeight")] = 0;
		m[QStringLiteral("displayHz")] = 0;
	}
	return m;
}
