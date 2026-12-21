#pragma once

#include "core/device/IKindleTransport.h"

namespace inkdesk {

// Fallback MTP transport using silent PowerShell Shell.Application COM if WPD cannot open.
class ShellMtpTransport final : public IKindleTransport {
public:
    DeviceInfo probeDevice() override;
    QVector<DeviceFile> listDocuments(QString* errorOut = nullptr) override;
    bool uploadFile(const QString& localPath,
                    const QString& remoteFileName,
                    TargetFolder folder,
                    const TransferProgressFn& onProgress,
                    const std::atomic<bool>& cancelled,
                    QString* errorOut = nullptr) override;
    bool deleteDocument(const QString& fileNameOrObjectId, QString* errorOut = nullptr) override;
};

} // namespace inkdesk
