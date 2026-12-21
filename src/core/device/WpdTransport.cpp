#include "core/device/WpdTransport.h"

#include <QFile>
#include <QFileInfo>
#include <algorithm>
#include <string>
#include <vector>

#ifdef Q_OS_WIN
#include <windows.h>
#include <objbase.h>
#include <propvarutil.h>
#include <PortableDeviceApi.h>
#include <PortableDevice.h>
#include <wrl/client.h>

using Microsoft::WRL::ComPtr;

namespace inkdesk {

namespace {

struct ComScope {
    bool shouldUninit = false;
    ComScope() {
        const HRESULT hr = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
        if (SUCCEEDED(hr)) {
            shouldUninit = true;
        }
    }
    ~ComScope() {
        if (shouldUninit) CoUninitialize();
    }
};

ComPtr<IPortableDeviceValues> createClientInfo() {
    ComPtr<IPortableDeviceValues> info;
    if (FAILED(CoCreateInstance(CLSID_PortableDeviceValues, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&info)))) {
        return nullptr;
    }
    info->SetStringValue(WPD_CLIENT_NAME, L"InkDesk");
    info->SetUnsignedIntegerValue(WPD_CLIENT_MAJOR_VERSION, 1);
    info->SetUnsignedIntegerValue(WPD_CLIENT_MINOR_VERSION, 0);
    info->SetUnsignedIntegerValue(WPD_CLIENT_REVISION, 0);
    info->SetUnsignedIntegerValue(WPD_CLIENT_SECURITY_QUALITY_OF_SERVICE, SECURITY_IMPERSONATION);
    return info;
}

QString getObjectName(IPortableDeviceProperties* props, LPCWSTR objectId) {
    ComPtr<IPortableDeviceKeyCollection> keys;
    if (FAILED(CoCreateInstance(CLSID_PortableDeviceKeyCollection, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&keys)))) {
        return {};
    }
    keys->Add(WPD_OBJECT_ORIGINAL_FILE_NAME);
    keys->Add(WPD_OBJECT_NAME);

    ComPtr<IPortableDeviceValues> vals;
    if (FAILED(props->GetValues(objectId, keys.Get(), &vals)) || !vals) {
        return {};
    }
    PWSTR str = nullptr;
    if (SUCCEEDED(vals->GetStringValue(WPD_OBJECT_ORIGINAL_FILE_NAME, &str)) && str) {
        QString out = QString::fromWCharArray(str);
        CoTaskMemFree(str);
        str = nullptr;
        if (!out.isEmpty()) return out;
    }
    str = nullptr;
    if (SUCCEEDED(vals->GetStringValue(WPD_OBJECT_NAME, &str)) && str) {
        QString out = QString::fromWCharArray(str);
        CoTaskMemFree(str);
        str = nullptr;
        return out;
    }
    return {};
}

bool getObjectMeta(IPortableDeviceProperties* props, LPCWSTR objectId, DeviceFile& out) {
    ComPtr<IPortableDeviceKeyCollection> keys;
    if (FAILED(CoCreateInstance(CLSID_PortableDeviceKeyCollection, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&keys)))) {
        return false;
    }
    keys->Add(WPD_OBJECT_ORIGINAL_FILE_NAME);
    keys->Add(WPD_OBJECT_NAME);
    keys->Add(WPD_OBJECT_SIZE);
    keys->Add(WPD_OBJECT_CONTENT_TYPE);

    ComPtr<IPortableDeviceValues> vals;
    if (FAILED(props->GetValues(objectId, keys.Get(), &vals)) || !vals) {
        return false;
    }

    out.objectId = QString::fromWCharArray(objectId);
    PWSTR str = nullptr;
    if (SUCCEEDED(vals->GetStringValue(WPD_OBJECT_ORIGINAL_FILE_NAME, &str)) && str) {
        out.name = QString::fromWCharArray(str);
        CoTaskMemFree(str);
        str = nullptr;
    }
    if (out.name.isEmpty()) {
        str = nullptr;
        if (SUCCEEDED(vals->GetStringValue(WPD_OBJECT_NAME, &str)) && str) {
            out.name = QString::fromWCharArray(str);
            CoTaskMemFree(str);
            str = nullptr;
        }
    }

    ULONGLONG sz = 0;
    if (SUCCEEDED(vals->GetUnsignedLargeIntegerValue(WPD_OBJECT_SIZE, &sz))) {
        out.sizeBytes = static_cast<qint64>(sz);
    }
    GUID contentType{};
    if (SUCCEEDED(vals->GetGuidValue(WPD_OBJECT_CONTENT_TYPE, &contentType))) {
        out.isFolder = IsEqualGUID(contentType, WPD_CONTENT_TYPE_FOLDER) ||
                       IsEqualGUID(contentType, WPD_CONTENT_TYPE_FUNCTIONAL_OBJECT);
    }
    return !out.name.isEmpty();
}

std::vector<std::wstring> enumChildIds(IPortableDeviceContent* content, LPCWSTR parentId) {
    std::vector<std::wstring> result;
    ComPtr<IEnumPortableDeviceObjectIDs> enumerator;
    if (FAILED(content->EnumObjects(0, parentId, nullptr, &enumerator)) || !enumerator) {
        return result;
    }
    constexpr DWORD kBatch = 32;
    while (true) {
        PWSTR ids[kBatch]{};
        DWORD fetched = 0;
        const HRESULT hr = enumerator->Next(kBatch, ids, &fetched);
        for (DWORD i = 0; i < fetched; ++i) {
            if (ids[i]) {
                result.emplace_back(ids[i]);
                CoTaskMemFree(ids[i]);
            }
        }
        if (FAILED(hr) || fetched == 0) break;
    }
    return result;
}

bool openKindleDevice(DeviceInfo& info,
                      ComPtr<IPortableDevice>& outDevice,
                      ComPtr<IPortableDeviceContent>& outContent,
                      ComPtr<IPortableDeviceProperties>& outProps) {
    ComPtr<IPortableDeviceManager> mgr;
    if (FAILED(CoCreateInstance(CLSID_PortableDeviceManager, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&mgr)))) {
        info.error = QStringLiteral("无法初始化 Windows WPD 设备管理器");
        return false;
    }

    DWORD count = 0;
    if (FAILED(mgr->GetDevices(nullptr, &count)) || count == 0) {
        info.error = QStringLiteral("未检测到已连接的 MTP 设备");
        return false;
    }

    std::vector<PWSTR> deviceIds(count, nullptr);
    if (FAILED(mgr->GetDevices(deviceIds.data(), &count))) {
        info.error = QStringLiteral("枚举 MTP 设备失败");
        return false;
    }

    std::wstring matchedId;
    QString matchedFriendly;

    for (DWORD i = 0; i < count; ++i) {
        if (!deviceIds[i]) continue;
        DWORD nameLen = 0;
        mgr->GetDeviceFriendlyName(deviceIds[i], nullptr, &nameLen);
        QString friendly;
        if (nameLen > 0) {
            std::wstring buf(nameLen, L'\0');
            if (SUCCEEDED(mgr->GetDeviceFriendlyName(deviceIds[i], buf.data(), &nameLen))) {
                friendly = QString::fromWCharArray(buf.c_str());
            }
        }
        DWORD descLen = 0;
        mgr->GetDeviceDescription(deviceIds[i], nullptr, &descLen);
        QString desc;
        if (descLen > 0) {
            std::wstring buf(descLen, L'\0');
            if (SUCCEEDED(mgr->GetDeviceDescription(deviceIds[i], buf.data(), &descLen))) {
                desc = QString::fromWCharArray(buf.c_str());
            }
        }
        if (matchedId.empty() &&
            (friendly.contains(QStringLiteral("Kindle"), Qt::CaseInsensitive) ||
             desc.contains(QStringLiteral("Kindle"), Qt::CaseInsensitive))) {
            matchedId = deviceIds[i];
            matchedFriendly = friendly.isEmpty() ? desc : friendly;
        }
        CoTaskMemFree(deviceIds[i]);
    }

    if (matchedId.empty()) {
        info.error = QStringLiteral("未检测到 Kindle，请使用 USB 线连接并保持设备亮屏解锁");
        return false;
    }

    ComPtr<IPortableDevice> dev;
    if (FAILED(CoCreateInstance(CLSID_PortableDeviceFTM, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&dev)))) {
        if (FAILED(CoCreateInstance(CLSID_PortableDevice, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&dev)))) {
            info.error = QStringLiteral("创建 WPD 设备会话失败");
            return false;
        }
    }

    auto clientInfo = createClientInfo();
    const HRESULT hrOpen = dev->Open(matchedId.c_str(), clientInfo.Get());
    if (FAILED(hrOpen)) {
        info.error = QStringLiteral("打开 Kindle WPD 会话失败 (0x%1)，请确保设备已解锁且未同时被 Calibre 占用")
                         .arg(static_cast<unsigned long>(hrOpen), 8, 16, QLatin1Char('0'));
        return false;
    }

    ComPtr<IPortableDeviceContent> content;
    ComPtr<IPortableDeviceProperties> props;
    if (FAILED(dev->Content(&content)) || FAILED(content->Properties(&props))) {
        info.error = QStringLiteral("无法读取 Kindle 存储接口");
        return false;
    }

    info.connected = true;
    info.deviceId = QString::fromStdWString(matchedId);
    info.friendlyName = matchedFriendly;
    info.modelName = matchedFriendly;
    info.transportName = QStringLiteral("WPD");

    // Locate first storage object under WPD_DEVICE_OBJECT_ID
    const auto roots = enumChildIds(content.Get(), WPD_DEVICE_OBJECT_ID);
    if (!roots.empty()) {
        const std::wstring storageId = roots.front();
        info.storageObjectId = QString::fromStdWString(storageId);

        ComPtr<IPortableDeviceKeyCollection> capKeys;
        if (SUCCEEDED(CoCreateInstance(CLSID_PortableDeviceKeyCollection, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&capKeys)))) {
            capKeys->Add(WPD_STORAGE_CAPACITY);
            capKeys->Add(WPD_STORAGE_FREE_SPACE_IN_BYTES);
            ComPtr<IPortableDeviceValues> capVals;
            if (SUCCEEDED(props->GetValues(storageId.c_str(), capKeys.Get(), &capVals)) && capVals) {
                ULONGLONG total = 0, free = 0;
                if (SUCCEEDED(capVals->GetUnsignedLargeIntegerValue(WPD_STORAGE_CAPACITY, &total))) {
                    info.totalBytes = static_cast<qint64>(total);
                }
                if (SUCCEEDED(capVals->GetUnsignedLargeIntegerValue(WPD_STORAGE_FREE_SPACE_IN_BYTES, &free))) {
                    info.freeBytes = static_cast<qint64>(free);
                }
            }
        }

        // Locate documents and fonts directories
        for (const auto& cid : enumChildIds(content.Get(), storageId.c_str())) {
            const QString nm = getObjectName(props.Get(), cid.c_str());
            if (nm.compare(QStringLiteral("documents"), Qt::CaseInsensitive) == 0) {
                info.documentsObjectId = QString::fromStdWString(cid);
            } else if (nm.compare(QStringLiteral("fonts"), Qt::CaseInsensitive) == 0) {
                info.fontsObjectId = QString::fromStdWString(cid);
            }
        }
    }

    outDevice = dev;
    outContent = content;
    outProps = props;
    return true;
}

} // namespace

DeviceInfo WpdTransport::probeDevice() {
    ComScope com;
    DeviceInfo info;
    ComPtr<IPortableDevice> dev;
    ComPtr<IPortableDeviceContent> content;
    ComPtr<IPortableDeviceProperties> props;
    openKindleDevice(info, dev, content, props);
    return info;
}

QVector<DeviceFile> WpdTransport::listDocuments(QString* errorOut) {
    ComScope com;
    QVector<DeviceFile> files;
    DeviceInfo info;
    ComPtr<IPortableDevice> dev;
    ComPtr<IPortableDeviceContent> content;
    ComPtr<IPortableDeviceProperties> props;
    if (!openKindleDevice(info, dev, content, props)) {
        if (errorOut) *errorOut = info.error;
        return files;
    }
    if (info.documentsObjectId.isEmpty()) {
        if (errorOut) *errorOut = QStringLiteral("未找到 Kindle documents 目录");
        return files;
    }

    const std::wstring docsId = info.documentsObjectId.toStdWString();
    const auto children = enumChildIds(content.Get(), docsId.c_str());
    files.reserve(static_cast<int>(children.size()));
    for (const auto& cid : children) {
        DeviceFile df;
        if (getObjectMeta(props.Get(), cid.c_str(), df)) {
            files.append(std::move(df));
        }
    }
    return files;
}

bool WpdTransport::uploadFile(const QString& localPath,
                              const QString& remoteFileName,
                              TargetFolder folder,
                              const TransferProgressFn& onProgress,
                              const std::atomic<bool>& cancelled,
                              QString* errorOut) {
    ComScope com;
    QFile file(localPath);
    if (!file.open(QIODevice::ReadOnly)) {
        if (errorOut) *errorOut = QStringLiteral("无法读取本地文件：%1").arg(localPath);
        return false;
    }
    const qint64 fileSize = file.size();

    DeviceInfo info;
    ComPtr<IPortableDevice> dev;
    ComPtr<IPortableDeviceContent> content;
    ComPtr<IPortableDeviceProperties> props;
    if (!openKindleDevice(info, dev, content, props)) {
        if (errorOut) *errorOut = info.error;
        return false;
    }

    const QString parentIdQ = (folder == TargetFolder::Fonts) ? info.fontsObjectId : info.documentsObjectId;
    if (parentIdQ.isEmpty()) {
        if (errorOut) *errorOut = QStringLiteral("Kindle 目标目录不可用（请检查设备是否解锁）");
        return false;
    }
    const std::wstring parentId = parentIdQ.toStdWString();

    // Check if already exists with same name -> skip or replace? If identical size, skip cleanly.
    for (const auto& cid : enumChildIds(content.Get(), parentId.c_str())) {
        DeviceFile existing;
        if (getObjectMeta(props.Get(), cid.c_str(), existing) &&
            existing.name.compare(remoteFileName, Qt::CaseInsensitive) == 0) {
            if (existing.sizeBytes == fileSize) {
                if (onProgress) onProgress(fileSize, fileSize);
                return true;
            }
            // Remove stale/differing copy before re-uploading
            ComPtr<IPortableDevicePropVariantCollection> delCol;
            HRESULT hrDel = E_FAIL;
            if (SUCCEEDED(CoCreateInstance(CLSID_PortableDevicePropVariantCollection, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&delCol)))) {
                PROPVARIANT pv{};
                PropVariantInit(&pv);
                pv.vt = VT_LPWSTR;
                pv.pwszVal = const_cast<LPWSTR>(cid.c_str());
                hrDel = delCol->Add(&pv);
                if (SUCCEEDED(hrDel)) {
                    hrDel = content->Delete(PORTABLE_DEVICE_DELETE_NO_RECURSION, delCol.Get(), nullptr);
                }
                // pv.pwszVal aliases cid.c_str(); Add() copies, so do not PropVariantClear here.
            }
            if (FAILED(hrDel)) {
                if (errorOut) {
                    *errorOut = QStringLiteral("覆盖设备上同名旧文件失败 (0x%1)：%2")
                                    .arg(static_cast<unsigned long>(hrDel), 8, 16, QLatin1Char('0'))
                                    .arg(remoteFileName);
                }
                return false;
            }
            break;
        }
    }

    ComPtr<IPortableDeviceValues> objProps;
    if (FAILED(CoCreateInstance(CLSID_PortableDeviceValues, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&objProps)))) {
        if (errorOut) *errorOut = QStringLiteral("创建 WPD 属性对象失败");
        return false;
    }

    const std::wstring wRemoteName = remoteFileName.toStdWString();
    QString baseTitle = remoteFileName;
    const int dotPos = baseTitle.lastIndexOf(QLatin1Char('.'));
    if (dotPos > 0) baseTitle = baseTitle.left(dotPos);
    const std::wstring wNameOnly = baseTitle.toStdWString();

    objProps->SetStringValue(WPD_OBJECT_PARENT_ID, parentId.c_str());
    objProps->SetUnsignedLargeIntegerValue(WPD_OBJECT_SIZE, static_cast<ULONGLONG>(fileSize));
    objProps->SetStringValue(WPD_OBJECT_ORIGINAL_FILE_NAME, wRemoteName.c_str());
    objProps->SetStringValue(WPD_OBJECT_NAME, wNameOnly.c_str());
    objProps->SetGuidValue(WPD_OBJECT_CONTENT_TYPE, WPD_CONTENT_TYPE_DOCUMENT);
    objProps->SetGuidValue(WPD_OBJECT_FORMAT, WPD_OBJECT_FORMAT_UNSPECIFIED);

    ComPtr<IStream> tempStream;
    DWORD optimalChunk = 64 * 1024;
    const HRESULT hrCreate = content->CreateObjectWithPropertiesAndData(
        objProps.Get(), &tempStream, &optimalChunk, nullptr);
    if (FAILED(hrCreate) || !tempStream) {
        if (errorOut) {
            *errorOut = QStringLiteral("WPD 创建传输流失败 (0x%1)")
                            .arg(static_cast<unsigned long>(hrCreate), 8, 16, QLatin1Char('0'));
        }
        return false;
    }

    ComPtr<IPortableDeviceDataStream> finalStream;
    if (FAILED(tempStream.As(&finalStream)) || !finalStream) {
        if (errorOut) *errorOut = QStringLiteral("获取 WPD 数据流接口失败");
        return false;
    }

    const DWORD chunkSize = std::clamp<DWORD>(optimalChunk, 32 * 1024, 512 * 1024);
    std::vector<char> buffer(chunkSize);
    qint64 sent = 0;

    while (!file.atEnd()) {
        if (cancelled.load()) {
            finalStream->Cancel();
            if (errorOut) *errorOut = QStringLiteral("传输已取消");
            return false;
        }
        const qint64 n = file.read(buffer.data(), static_cast<qint64>(chunkSize));
        if (n < 0) {
            finalStream->Cancel();
            if (errorOut) *errorOut = QStringLiteral("读取本地文件出错");
            return false;
        }
        if (n == 0) break;

        ULONG written = 0;
        const HRESULT hrW = finalStream->Write(buffer.data(), static_cast<ULONG>(n), &written);
        if (FAILED(hrW) || written != static_cast<ULONG>(n)) {
            finalStream->Cancel();
            if (errorOut) {
                *errorOut = QStringLiteral("WPD 写入流中断 (0x%1)")
                                .arg(static_cast<unsigned long>(hrW), 8, 16, QLatin1Char('0'));
            }
            return false;
        }
        sent += written;
        if (onProgress) onProgress(sent, fileSize);
    }

    const HRESULT hrCommit = finalStream->Commit(STGC_DEFAULT);
    if (FAILED(hrCommit)) {
        if (errorOut) {
            *errorOut = QStringLiteral("WPD 提交文件失败 (0x%1)")
                            .arg(static_cast<unsigned long>(hrCommit), 8, 16, QLatin1Char('0'));
        }
        return false;
    }
    return true;
}

bool WpdTransport::deleteDocument(const QString& fileNameOrObjectId, QString* errorOut) {
    ComScope com;
    DeviceInfo info;
    ComPtr<IPortableDevice> dev;
    ComPtr<IPortableDeviceContent> content;
    ComPtr<IPortableDeviceProperties> props;
    if (!openKindleDevice(info, dev, content, props)) {
        if (errorOut) *errorOut = info.error;
        return false;
    }
    if (info.documentsObjectId.isEmpty()) {
        if (errorOut) *errorOut = QStringLiteral("未找到 Kindle documents 目录");
        return false;
    }

    std::wstring targetId;
    const std::wstring docsId = info.documentsObjectId.toStdWString();
    for (const auto& cid : enumChildIds(content.Get(), docsId.c_str())) {
        if (QString::fromStdWString(cid) == fileNameOrObjectId) {
            targetId = cid;
            break;
        }
        if (getObjectName(props.Get(), cid.c_str()).compare(fileNameOrObjectId, Qt::CaseInsensitive) == 0) {
            targetId = cid;
            break;
        }
    }
    if (targetId.empty()) {
        if (errorOut) *errorOut = QStringLiteral("设备上未找到目标文件：%1").arg(fileNameOrObjectId);
        return false;
    }

    ComPtr<IPortableDevicePropVariantCollection> delCol;
    if (FAILED(CoCreateInstance(CLSID_PortableDevicePropVariantCollection, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&delCol)))) {
        if (errorOut) *errorOut = QStringLiteral("创建删除集合失败");
        return false;
    }
    PROPVARIANT pv{};
    PropVariantInit(&pv);
    pv.vt = VT_LPWSTR;
    pv.pwszVal = const_cast<LPWSTR>(targetId.c_str());
    const HRESULT hrAdd = delCol->Add(&pv);
    if (FAILED(hrAdd)) {
        if (errorOut) {
            *errorOut = QStringLiteral("构建删除请求失败 (0x%1)")
                            .arg(static_cast<unsigned long>(hrAdd), 8, 16, QLatin1Char('0'));
        }
        return false;
    }

    const HRESULT hr = content->Delete(PORTABLE_DEVICE_DELETE_NO_RECURSION, delCol.Get(), nullptr);
    if (FAILED(hr)) {
        if (errorOut) {
            *errorOut = QStringLiteral("从 Kindle 移除文件失败 (0x%1)")
                            .arg(static_cast<unsigned long>(hr), 8, 16, QLatin1Char('0'));
        }
        return false;
    }
    return true;
}

bool WpdTransport::downloadDocument(const QString& fileName,
                                    const QString& localDestPath,
                                    QString* errorOut) {
    if (errorOut) errorOut->clear();
    ComScope com;
    DeviceInfo info;
    ComPtr<IPortableDevice> dev;
    ComPtr<IPortableDeviceContent> content;
    ComPtr<IPortableDeviceProperties> props;
    if (!openKindleDevice(info, dev, content, props)) {
        if (errorOut) *errorOut = info.error;
        return false;
    }
    if (info.documentsObjectId.isEmpty()) {
        if (errorOut) *errorOut = QStringLiteral("未找到 Kindle documents 目录");
        return false;
    }

    // Locate the target object inside documents.
    std::wstring targetId;
    const std::wstring docsId = info.documentsObjectId.toStdWString();
    for (const auto& cid : enumChildIds(content.Get(), docsId.c_str())) {
        if (QString::fromStdWString(cid) == fileName) {
            targetId = cid;
            break;
        }
        if (getObjectName(props.Get(), cid.c_str()).compare(fileName, Qt::CaseInsensitive) == 0) {
            targetId = cid;
            break;
        }
    }
    if (targetId.empty()) {
        if (errorOut) *errorOut = QStringLiteral("设备上未找到目标文件：%1").arg(fileName);
        return false;
    }

    ComPtr<IPortableDeviceResources> resources;
    if (FAILED(content->Transfer(&resources)) || !resources) {
        if (errorOut) *errorOut = QStringLiteral("获取 WPD 资源接口失败");
        return false;
    }

    ComPtr<IStream> stream;
    DWORD optimalChunk = 64 * 1024;
    const HRESULT hrStream = resources->GetStream(
        targetId.c_str(), WPD_RESOURCE_DEFAULT, STGM_READ, &optimalChunk, &stream);
    if (FAILED(hrStream) || !stream) {
        if (errorOut) {
            *errorOut = QStringLiteral("打开 WPD 下载流失败 (0x%1)")
                            .arg(static_cast<unsigned long>(hrStream), 8, 16, QLatin1Char('0'));
        }
        return false;
    }

    QFile out(localDestPath);
    if (!out.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
        if (errorOut) *errorOut = QStringLiteral("无法写入本地目标文件：%1").arg(localDestPath);
        return false;
    }

    const DWORD chunkSize = std::clamp<DWORD>(optimalChunk, 32 * 1024, 512 * 1024);
    std::vector<char> buffer(chunkSize);
    while (true) {
        ULONG read = 0;
        const HRESULT hrRead = stream->Read(buffer.data(), chunkSize, &read);
        if (FAILED(hrRead)) {
            if (errorOut) {
                *errorOut = QStringLiteral("WPD 读取流中断 (0x%1)")
                                .arg(static_cast<unsigned long>(hrRead), 8, 16, QLatin1Char('0'));
            }
            return false;
        }
        if (read == 0) break;
        if (out.write(buffer.data(), static_cast<qint64>(read)) != static_cast<qint64>(read)) {
            if (errorOut) *errorOut = QStringLiteral("写入本地文件失败：%1").arg(localDestPath);
            return false;
        }
    }
    out.close();
    return true;
}

} // namespace inkdesk

#else
namespace inkdesk {
DeviceInfo WpdTransport::probeDevice() { return {}; }
QVector<DeviceFile> WpdTransport::listDocuments(QString*) { return {}; }
bool WpdTransport::uploadFile(const QString&, const QString&, TargetFolder, const TransferProgressFn&, const std::atomic<bool>&, QString*) { return false; }
bool WpdTransport::deleteDocument(const QString&, QString*) { return false; }
bool WpdTransport::downloadDocument(const QString&, const QString&, QString*) { return false; }
} // namespace inkdesk
#endif
