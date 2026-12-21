#pragma once

#include "core/device/IKindleTransport.h"

namespace inkdesk {

// Native Windows Portable Devices (WPD COM) MTP transport for Kindle Paperwhite 6.
// Zero Explorer popups, real byte-level progress, exact free-space query.
class WpdTransport final : public IKindleTransport {
public:
    WpdTransport() = default;
    ~WpdTransport() override = default;

    DeviceInfo probeDevice() override;
    QVector<DeviceFile> listDocuments(QString* errorOut = nullptr) override;
    bool uploadFile(const QString& localPath,
                    const QString& remoteFileName,
                    TargetFolder folder,
                    const TransferProgressFn& onProgress,
                    const std::atomic<bool>& cancelled,
                    QString* errorOut = nullptr) override;
    bool deleteDocument(const QString& fileNameOrObjectId, QString* errorOut = nullptr) override;

    // Stage 2A: download a file (e.g. "My Clippings.txt") from the device's
    // documents folder to localDestPath via IPortableDeviceResources::GetStream.
    // Returns false with a message in errorOut when no device / file is found.
    bool downloadDocument(const QString& fileName,
                          const QString& localDestPath,
                          QString* errorOut = nullptr);
};

} // namespace inkdesk
