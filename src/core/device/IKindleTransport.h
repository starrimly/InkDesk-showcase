#pragma once

#include <QString>
#include <QVector>
#include <atomic>
#include <functional>

namespace inkdesk {

enum class TargetFolder {
    Documents,
    Fonts
};

struct DeviceInfo {
    bool connected = false;
    QString deviceId;
    QString friendlyName;
    QString modelName;
    QString transportName; // "WPD" or "ShellMTP"
    qint64 totalBytes = 0;
    qint64 freeBytes = 0;
    QString storageObjectId;
    QString documentsObjectId;
    QString fontsObjectId;
    QString error;
};

struct DeviceFile {
    QString objectId;
    QString name;
    qint64 sizeBytes = 0;
    bool isFolder = false;
};

using TransferProgressFn = std::function<void(qint64 bytesSent, qint64 totalBytes)>;

class IKindleTransport {
public:
    virtual ~IKindleTransport() = default;

    virtual DeviceInfo probeDevice() = 0;
    virtual QVector<DeviceFile> listDocuments(QString* errorOut = nullptr) = 0;
    virtual bool uploadFile(const QString& localPath,
                            const QString& remoteFileName,
                            TargetFolder folder,
                            const TransferProgressFn& onProgress,
                            const std::atomic<bool>& cancelled,
                            QString* errorOut = nullptr) = 0;
    virtual bool deleteDocument(const QString& fileNameOrObjectId, QString* errorOut = nullptr) = 0;
};

} // namespace inkdesk
