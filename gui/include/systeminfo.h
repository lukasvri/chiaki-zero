#ifndef CHIAKI_SYSTEMINFO_H
#define CHIAKI_SYSTEMINFO_H

#include <QString>
#include <QVariantMap>

class QWindow;

/**
 * What this PC is, for the per-PC recommendations in Settings (gui/src/qml/ui/SystemAdvice.js):
 *   os, steamDeck, gpuVendor ("intel" | "nvidia" | "amd" | "apple" | "other" | ""), gpuName,
 *   displayWidth, displayHeight (physical pixels), displayHz, link ("wifi" | "wired" | "other" | "").
 * vk_vendor / vk_name: the Vulkan device that renders, when known (0 / empty otherwise); it wins over
 * DXGI adapter 0 because on hybrid laptops the two can differ. Cheap enough to call when Settings opens.
 */
QVariantMap DetectSystemInfo(QWindow *window, quint32 vk_vendor, const QString &vk_name);

/** "intel", "nvidia", "amd", "apple", "other" or "" (0) for a PCI vendor id. */
QString GpuVendorFromId(quint32 vendor_id);

#endif // CHIAKI_SYSTEMINFO_H
