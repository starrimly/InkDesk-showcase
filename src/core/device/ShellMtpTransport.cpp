#include "core/device/ShellMtpTransport.h"

#include <QDir>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QProcess>

namespace inkdesk {

namespace {

bool runPowerShell(const QString& script, QString& stdOut, QString& stdErr, int timeoutMs = 60000) {
    QProcess p;
    p.start(QStringLiteral("powershell.exe"),
            {QStringLiteral("-NoProfile"), QStringLiteral("-WindowStyle"), QStringLiteral("Hidden"),
             QStringLiteral("-ExecutionPolicy"), QStringLiteral("Bypass"),
             QStringLiteral("-Command"), script});
    if (!p.waitForFinished(timeoutMs)) {
        p.kill();
        p.waitForFinished(2000); // reap the killed process before p goes out of scope
        stdErr = QStringLiteral("PowerShell MTP 超时");
        return false;
    }
    stdOut = QString::fromUtf8(p.readAllStandardOutput()).trimmed();
    stdErr = QString::fromUtf8(p.readAllStandardError()).trimmed();
    return p.exitStatus() == QProcess::NormalExit && p.exitCode() == 0;
}

} // namespace

DeviceInfo ShellMtpTransport::probeDevice() {
    DeviceInfo info;
    const QString ps = QStringLiteral(
        "$OutputEncoding=[Console]::OutputEncoding=[Text.UTF8Encoding]::new();"
        "$sh=New-Object -ComObject Shell.Application;"
        "$k=($sh.NameSpace(17).Items() | Where-Object { $_.Name -like 'Kindle*' } | Select-Object -First 1);"
        "if(-not $k){ exit 1 }"
        "$st=($k.GetFolder.Items() | Where-Object { $_.IsFolder } | Select-Object -First 1);"
        "$free=0;$cap=0;"
        "try{ $free=[long]$st.GetFolder.Self.ExtendedProperty('System.FreeSpace') }catch{};"
        "try{ $cap=[long]$st.GetFolder.Self.ExtendedProperty('System.Capacity') }catch{};"
        "@{name=$k.Name;free=$free;cap=$cap} | ConvertTo-Json -Compress");
    QString out, err;
    if (!runPowerShell(ps, out, err, 20000) || out.isEmpty()) {
        info.error = QStringLiteral("未检测到 Kindle");
        return info;
    }
    const auto doc = QJsonDocument::fromJson(out.toUtf8());
    if (doc.isObject()) {
        const auto o = doc.object();
        info.connected = true;
        info.friendlyName = o.value(QStringLiteral("name")).toString(QStringLiteral("Kindle"));
        info.modelName = info.friendlyName;
        info.transportName = QStringLiteral("ShellMTP");
        info.freeBytes = o.value(QStringLiteral("free")).toInteger();
        info.totalBytes = o.value(QStringLiteral("cap")).toInteger();
    }
    return info;
}

QVector<DeviceFile> ShellMtpTransport::listDocuments(QString* errorOut) {
    QVector<DeviceFile> files;
    const QString ps = QStringLiteral(
        "$OutputEncoding=[Console]::OutputEncoding=[Text.UTF8Encoding]::new();"
        "$sh=New-Object -ComObject Shell.Application;"
        "$k=($sh.NameSpace(17).Items() | Where-Object { $_.Name -like 'Kindle*' } | Select-Object -First 1);"
        "if(-not $k){ exit 1 }"
        "$st=($k.GetFolder.Items() | Where-Object { $_.IsFolder } | Select-Object -First 1);"
        "$docs=@($st.GetFolder.Items() | Where-Object { $_.Name -eq 'documents' })[0];"
        "if(-not $docs){ exit 2 }"
        "$arr=@(); foreach($it in @($docs.GetFolder.Items())){ "
        "$sz=0; try{ $sz=[long]$it.ExtendedProperty('System.Size') }catch{};"
        "$arr += @{name=$it.Name;size=$sz;isFolder=[bool]$it.IsFolder} };"
        "$arr | ConvertTo-Json -Compress");
    QString out, err;
    if (!runPowerShell(ps, out, err, 45000)) {
        if (errorOut) *errorOut = err.isEmpty() ? QStringLiteral("Shell MTP 列表读取失败") : err;
        return files;
    }
    const auto doc = QJsonDocument::fromJson(out.toUtf8());
    auto parseObj = [&](const QJsonObject& o) {
        DeviceFile f;
        f.name = o.value(QStringLiteral("name")).toString();
        f.objectId = f.name;
        f.sizeBytes = o.value(QStringLiteral("size")).toInteger();
        f.isFolder = o.value(QStringLiteral("isFolder")).toBool();
        if (!f.name.isEmpty()) files.append(f);
    };
    if (doc.isArray()) {
        for (const auto& v : doc.array()) parseObj(v.toObject());
    } else if (doc.isObject()) {
        parseObj(doc.object());
    }
    return files;
}

bool ShellMtpTransport::uploadFile(const QString& localPath,
                                   const QString& remoteFileName,
                                   TargetFolder folder,
                                   const TransferProgressFn& onProgress,
                                   const std::atomic<bool>& cancelled,
                                   QString* errorOut) {
    if (cancelled.load()) {
        if (errorOut) *errorOut = QStringLiteral("任务已取消");
        return false;
    }
    const QFileInfo fi(localPath);
    const QString dir = QDir::toNativeSeparators(fi.absolutePath()).replace(QLatin1Char('\''), QStringLiteral("''"));
    const QString fname = fi.fileName().replace(QLatin1Char('\''), QStringLiteral("''"));
    // The upload target name must match what the caller reports afterwards, otherwise the
    // polling loop below waits forever for a file that was actually copied under another name.
    QString targetName = remoteFileName.isEmpty() ? fi.fileName() : remoteFileName;
    targetName.replace(QLatin1Char('\''), QStringLiteral("''"));
    const QString targetDir = (folder == TargetFolder::Fonts) ? QStringLiteral("fonts") : QStringLiteral("documents");

    const QString ps = QStringLiteral(
        "$sh=New-Object -ComObject Shell.Application;"
        "$k=($sh.NameSpace(17).Items() | Where-Object { $_.Name -like 'Kindle*' } | Select-Object -First 1);"
        "if(-not $k){ exit 1 }"
        "$st=($k.GetFolder.Items() | Where-Object { $_.IsFolder } | Select-Object -First 1);"
        "$dst=@($st.GetFolder.Items() | Where-Object { $_.Name -eq '%1' })[0];"
        "if(-not $dst){ exit 2 }"
        "$src=$sh.NameSpace('%2'); $item=$src.ParseName('%3');"
        "if(-not $item){ exit 3 }"
        "$dst.GetFolder.CopyHere($item, 16);"
        "for($i=0;$i -lt 180;$i++){ Start-Sleep -Milliseconds 1000; "
        "if(@($dst.GetFolder.Items() | Where-Object { $_.Name -eq '%4' }).Count -gt 0){ exit 0 } };"
        "exit 4").arg(targetDir, dir, fname, targetName);

    QString out, err;
    const bool ok = runPowerShell(ps, out, err, 240000);
    if (ok && onProgress) onProgress(fi.size(), fi.size());
    if (!ok && errorOut) *errorOut = err.isEmpty() ? QStringLiteral("Shell MTP 拷贝超时或失败") : err;
    return ok;
}

bool ShellMtpTransport::deleteDocument(const QString& fileNameOrObjectId, QString* errorOut) {
    Q_UNUSED(fileNameOrObjectId);
    if (errorOut) *errorOut = QStringLiteral("Shell MTP 降级模式暂不支持直接删除，请切换 WPD 或在设备端移除");
    return false;
}

} // namespace inkdesk
