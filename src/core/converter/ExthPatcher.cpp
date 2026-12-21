#include "core/converter/ExthPatcher.h"

#include <QByteArray>
#include <QFile>
#include <QFileInfo>
#include <QSaveFile>
#include <QtEndian>

namespace inkdesk {

namespace {

constexpr int kUniqueIdSeed = 68;
constexpr int kNumberOfPdbRecords = 76;
constexpr int kFirstPdbRecord = 78;
constexpr int kMobiHeaderBase = 16;
constexpr int kMobiHeaderLength = 20;
constexpr int kTitleOffset = 84;

uint32_t readU32(const QByteArray& data, qsizetype ofs) {
    return qFromBigEndian<uint32_t>(reinterpret_cast<const uchar*>(data.constData() + ofs));
}

uint16_t readU16(const QByteArray& data, qsizetype ofs) {
    return qFromBigEndian<uint16_t>(reinterpret_cast<const uchar*>(data.constData() + ofs));
}

void writeU32InPlace(QByteArray& b, qsizetype ofs, uint32_t val) {
    uchar tmp[4];
    qToBigEndian<uint32_t>(val, tmp);
    b.replace(ofs, 4, reinterpret_cast<const char*>(tmp), 4);
}

void appendU32(QByteArray& dst, uint32_t val) {
    uchar tmp[4];
    qToBigEndian<uint32_t>(val, tmp);
    dst.append(reinterpret_cast<const char*>(tmp), 4);
}

void appendU16(QByteArray& dst, uint16_t val) {
    uchar tmp[2];
    qToBigEndian<uint16_t>(val, tmp);
    dst.append(reinterpret_cast<const char*>(tmp), 2);
}

qint64 readBigEndianInt(const QByteArray& b) {
    qint64 v = 0;
    for (char c : b) {
        v = (v << 8) | static_cast<unsigned char>(c);
    }
    return v;
}

bool insertExth501PdocIntoPdb(const QByteArray& datain, QByteArray& outData, QString* errorOut) {
    if (datain.size() < kFirstPdbRecord + 16) {
        if (errorOut) *errorOut = QStringLiteral("无效 PalmDB 头，无法插入 EXTH 501");
        return false;
    }
    const uint16_t nsec = readU16(datain, kNumberOfPdbRecords);
    if (nsec < 1 || static_cast<qsizetype>(kFirstPdbRecord + nsec * 8) > datain.size()) {
        if (errorOut) *errorOut = QStringLiteral("PalmDB record 表异常");
        return false;
    }

    const uint32_t rec0Start = readU32(datain, kFirstPdbRecord);
    const uint32_t rec0End = (nsec == 1) ? static_cast<uint32_t>(datain.size())
                                         : readU32(datain, kFirstPdbRecord + 8);
    if (rec0Start >= rec0End || rec0End > static_cast<uint32_t>(datain.size())) {
        if (errorOut) *errorOut = QStringLiteral("PalmDB Record 0 边界异常");
        return false;
    }

    QByteArray rec0 = datain.mid(static_cast<qsizetype>(rec0Start), static_cast<qsizetype>(rec0End - rec0Start));
    if (rec0.size() < kTitleOffset + 4) {
        if (errorOut) *errorOut = QStringLiteral("Record 0 长度不足");
        return false;
    }

    const uint32_t ebase = kMobiHeaderBase + readU32(rec0, kMobiHeaderLength);
    if (static_cast<qsizetype>(ebase + 12) > rec0.size() || rec0.mid(static_cast<qsizetype>(ebase), 4) != "EXTH") {
        if (errorOut) *errorOut = QStringLiteral("Record 0 缺少有效 EXTH 区段");
        return false;
    }

    const uint32_t elen = readU32(rec0, static_cast<qsizetype>(ebase + 4));
    const uint32_t ecnt = readU32(rec0, static_cast<qsizetype>(ebase + 8));
    constexpr uint32_t newRecSize = 12; // 4B type + 4B len + 4B "PDOC"

    QByteArray newRec0;
    newRec0.reserve(rec0.size() + static_cast<qsizetype>(newRecSize));
    newRec0.append(rec0.constData(), static_cast<qsizetype>(ebase + 4));
    appendU32(newRec0, elen + newRecSize);
    appendU32(newRec0, ecnt + 1);
    appendU32(newRec0, 501u);
    appendU32(newRec0, newRecSize);
    newRec0.append("PDOC", 4);
    newRec0.append(rec0.constData() + ebase + 12, rec0.size() - static_cast<qsizetype>(ebase + 12));

    // Shift MOBI full-name title offset inside Record 0
    const uint32_t oldTitleOfs = readU32(newRec0, kTitleOffset);
    writeU32InPlace(newRec0, kTitleOffset, oldTitleOfs + newRecSize);

    // Rebuild PalmDB with updated record offsets (+12 bytes for records 1..nsec-1)
    const int64_t dif = static_cast<int64_t>(newRec0.size()) - static_cast<int64_t>(rec0.size());
    outData.clear();
    outData.reserve(datain.size() + static_cast<qsizetype>(dif) + 16);
    outData.append(datain.constData(), kUniqueIdSeed);
    appendU32(outData, 2u * nsec + 1u);
    outData.append(datain.constData() + kUniqueIdSeed + 4, kNumberOfPdbRecords - (kUniqueIdSeed + 4));
    appendU16(outData, nsec);

    appendU32(outData, rec0Start);
    appendU32(outData, 0u);
    for (uint32_t i = 1; i < nsec; ++i) {
        const uint32_t ofs = static_cast<uint32_t>(static_cast<int64_t>(readU32(datain, kFirstPdbRecord + static_cast<qsizetype>(i) * 8)) + dif);
        const uint32_t flg = readU32(datain, kFirstPdbRecord + static_cast<qsizetype>(i) * 8 + 4);
        appendU32(outData, ofs);
        appendU32(outData, flg);
    }

    const int64_t lpad = static_cast<int64_t>(rec0Start) - static_cast<int64_t>(kFirstPdbRecord + 8 * nsec);
    if (lpad > 0) outData.append(QByteArray(static_cast<qsizetype>(lpad), '\0'));
    outData.append(newRec0);
    outData.append(datain.constData() + rec0End, datain.size() - static_cast<qsizetype>(rec0End));
    return true;
}

} // namespace

ExthInfo ExthPatcher::inspectFile(const QString& azw3Path) {
    ExthInfo info;
    QFile f(azw3Path);
    if (!f.open(QIODevice::ReadOnly)) return info;
    const QByteArray head = f.read(512 * 1024);
    f.close();

    const qsizetype exthPos = head.indexOf("EXTH");
    if (exthPos < 0 || exthPos + 12 > head.size()) return info;

    const uint32_t count = readU32(head, exthPos + 8);
    qsizetype p = exthPos + 12;
    info.valid = true;

    for (uint32_t i = 0; i < count; ++i) {
        if (p + 8 > head.size()) break;
        const uint32_t type = readU32(head, p);
        const uint32_t len = readU32(head, p + 4);
        if (len < 8 || p + static_cast<qsizetype>(len) > head.size()) break;
        const QByteArray val = head.mid(p + 8, static_cast<qsizetype>(len - 8));
        switch (type) {
            case 501: info.cdetype = QString::fromUtf8(val); break;
            case 503: info.title = QString::fromUtf8(val); break;
            case 113: info.asin = QString::fromUtf8(val); break;
            case 524: info.language = QString::fromUtf8(val); break;
            case 525: info.writingMode = QString::fromUtf8(val); break;
            case 201: info.coverOffset = readBigEndianInt(val); break;
            case 202: info.thumbOffset = readBigEndianInt(val); break;
            default: break;
        }
        p += static_cast<qsizetype>(len);
    }
    return info;
}

bool ExthPatcher::patchPdoc(const QString& azw3Path, QString* errorOut) {
    QFile f(azw3Path);
    if (!f.open(QIODevice::ReadOnly)) {
        if (errorOut) *errorOut = QStringLiteral("无法打开文件进行 PDOC 补丁：%1").arg(azw3Path);
        return false;
    }
    const QByteArray fullBytes = f.readAll();
    f.close();
    const QByteArray head = fullBytes.left(512 * 1024);

    const qsizetype exthPos = head.indexOf("EXTH");
    if (exthPos < 0 || exthPos + 12 > head.size()) {
        if (errorOut) *errorOut = QStringLiteral("文件缺少 EXTH 头");
        return false;
    }

    QByteArray patched;
    // Fast path: EXTH 501 already exists -> overwrite the record payload.
    const uint32_t count = readU32(head, exthPos + 8);
    qsizetype p = exthPos + 12;
    for (uint32_t i = 0; i < count; ++i) {
        if (p + 8 > head.size()) break;
        const uint32_t type = readU32(head, p);
        const uint32_t len = readU32(head, p + 4);
        if (len < 8 || p + static_cast<qsizetype>(len) > head.size()) break;
        if (type == 501) {
            if (len < 12) {
                if (errorOut) *errorOut = QStringLiteral("EXTH 501 字段长度异常");
                return false;
            }
            patched = fullBytes;
            patched.replace(p + 8, 4, "PDOC", 4);
            break;
        }
        p += static_cast<qsizetype>(len);
    }

    if (patched.isEmpty()) {
        // Insert path: KindleGen KF8 outputs often omit EXTH 501 -> insert new EXTH 501="PDOC" into PalmDB Record 0
        if (!insertExth501PdocIntoPdb(fullBytes, patched, errorOut)) {
            return false;
        }
    }

    // QSaveFile writes to a sibling temp file and only renames over the target on commit(),
    // so a failed/short write can never leave a truncated AZW3 behind.
    QSaveFile out(azw3Path);
    if (!out.open(QIODevice::WriteOnly)) {
        if (errorOut) *errorOut = QStringLiteral("无法写回 PDOC 补丁文件：%1").arg(azw3Path);
        return false;
    }
    if (out.write(patched) != patched.size()) {
        if (errorOut) *errorOut = QStringLiteral("写回 PDOC 补丁数据不完整");
        out.cancelWriting();
        return false;
    }
    if (!out.commit()) {
        if (errorOut) *errorOut = QStringLiteral("原子替换 PDOC 补丁文件失败：%1").arg(out.errorString());
        return false;
    }
    return true;
}

} // namespace inkdesk
