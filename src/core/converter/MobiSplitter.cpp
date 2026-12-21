#include "core/converter/MobiSplitter.h"

#include <QFile>
#include <QtEndian>
#include <cstdint>
#include <utility>
#include <vector>

namespace inkdesk {

namespace {

constexpr int kUniqueIdSeed = 68;
constexpr int kNumberOfPdbRecords = 76;
constexpr int kFirstPdbRecord = 78;

constexpr int kMobiHeaderBase = 16;
constexpr int kMobiHeaderLength = 20;
constexpr int kMobiVersion = 36;
constexpr int kTitleOffset = 84;
constexpr int kFirstRescRecord = 108;
constexpr int kHuffTblOff = 120;
constexpr int kKf8FdstIndex = 192;
constexpr int kLastContentIndex = 194;
constexpr int kFcisIndex = 200;
constexpr int kFlisIndex = 208;
constexpr int kDatpIndex = 256;

uint32_t readU32(const QByteArray& b, int ofs) {
    return qFromBigEndian<uint32_t>(reinterpret_cast<const uchar*>(b.constData() + ofs));
}

uint16_t readU16(const QByteArray& b, int ofs) {
    return qFromBigEndian<uint16_t>(reinterpret_cast<const uchar*>(b.constData() + ofs));
}

void writeU32InPlace(QByteArray& b, int ofs, uint32_t val) {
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

bool getSecAddr(const QByteArray& data, uint32_t secno, uint32_t& startOut, uint32_t& endOut) {
    if (data.size() < kFirstPdbRecord) return false;
    const uint16_t nsec = readU16(data, kNumberOfPdbRecords);
    if (secno >= nsec) return false;
    if (static_cast<qsizetype>(kFirstPdbRecord + (secno + 1) * 8) > data.size()) return false;
    startOut = readU32(data, kFirstPdbRecord + static_cast<int>(secno) * 8);
    if (secno == static_cast<uint32_t>(nsec - 1)) {
        endOut = static_cast<uint32_t>(data.size());
    } else {
        endOut = readU32(data, kFirstPdbRecord + static_cast<int>(secno + 1) * 8);
    }
    return startOut <= endOut && endOut <= static_cast<uint32_t>(data.size());
}

QByteArray readSection(const QByteArray& data, uint32_t secno) {
    uint32_t s = 0, e = 0;
    if (!getSecAddr(data, secno, s, e)) return {};
    return data.mid(static_cast<qsizetype>(s), static_cast<qsizetype>(e - s));
}

QByteArray writeSection(const QByteArray& datain, uint32_t secno, const QByteArray& secdata) {
    if (datain.size() < kFirstPdbRecord) return {};
    const uint16_t nsec = readU16(datain, kNumberOfPdbRecords);
    if (secno >= nsec) return {};
    uint32_t zeroStart = 0, zeroEnd = 0;
    uint32_t secStart = 0, secEnd = 0;
    if (!getSecAddr(datain, 0, zeroStart, zeroEnd) || !getSecAddr(datain, secno, secStart, secEnd)) {
        return {};
    }
    if (secStart < zeroStart || secEnd < secStart) return {};
    const int64_t dif = static_cast<int64_t>(secdata.size()) - static_cast<int64_t>(secEnd - secStart);

    QByteArray out;
    out.reserve(datain.size() + static_cast<qsizetype>(dif) + 16);
    out.append(datain.constData(), kUniqueIdSeed);
    appendU32(out, 2u * nsec + 1u);
    out.append(datain.constData() + kUniqueIdSeed + 4, kNumberOfPdbRecords - (kUniqueIdSeed + 4));
    appendU16(out, nsec);

    for (uint32_t i = 0; i < secno; ++i) {
        const uint32_t ofs = readU32(datain, kFirstPdbRecord + static_cast<int>(i) * 8);
        const uint32_t flg = readU32(datain, kFirstPdbRecord + static_cast<int>(i) * 8 + 4);
        appendU32(out, ofs);
        appendU32(out, flg);
    }
    appendU32(out, secStart);
    appendU32(out, 2u * secno);
    for (uint32_t i = secno + 1; i < nsec; ++i) {
        const uint32_t ofs = static_cast<uint32_t>(static_cast<int64_t>(readU32(datain, kFirstPdbRecord + static_cast<int>(i) * 8)) + dif);
        const uint32_t flg = readU32(datain, kFirstPdbRecord + static_cast<int>(i) * 8 + 4);
        appendU32(out, ofs);
        appendU32(out, flg);
    }
    const int64_t lpad = static_cast<int64_t>(zeroStart) - static_cast<int64_t>(kFirstPdbRecord + 8 * nsec);
    if (lpad > 0) out.append(QByteArray(static_cast<qsizetype>(lpad), '\0'));
    out.append(datain.constData() + zeroStart, static_cast<qsizetype>(secStart - zeroStart));
    out.append(secdata);
    out.append(datain.constData() + secEnd, datain.size() - static_cast<qsizetype>(secEnd));
    return out;
}

QByteArray deleteSectionRange(const QByteArray& datain, uint32_t firstsec, uint32_t lastsec) {
    if (datain.size() < kFirstPdbRecord) return {};
    uint32_t firstStart = 0, firstEnd = 0;
    uint32_t lastStart = 0, lastEnd = 0;
    uint32_t zeroStart = 0, zeroEnd = 0;
    const uint16_t nsec = readU16(datain, kNumberOfPdbRecords);
    if (firstsec > lastsec || lastsec >= nsec) return {};
    if (!getSecAddr(datain, firstsec, firstStart, firstEnd) ||
        !getSecAddr(datain, lastsec, lastStart, lastEnd) ||
        !getSecAddr(datain, 0, zeroStart, zeroEnd)) {
        return {};
    }
    if (firstStart < zeroStart || lastEnd < lastStart || nsec <= (lastsec - firstsec)) return {};

    const uint32_t removedCount = lastsec - firstsec + 1;
    const uint16_t newNsec = static_cast<uint16_t>(nsec - removedCount);
    const uint32_t dif = (lastEnd - firstStart) + 8u * removedCount;
    const uint32_t newStart = zeroStart - 8u * removedCount;

    QByteArray out;
    out.reserve(datain.size() - static_cast<qsizetype>(dif) + 16);
    out.append(datain.constData(), kUniqueIdSeed);
    appendU32(out, 2u * newNsec + 1u);
    out.append(datain.constData() + kUniqueIdSeed + 4, kNumberOfPdbRecords - (kUniqueIdSeed + 4));
    appendU16(out, newNsec);

    for (uint32_t i = 0; i < firstsec; ++i) {
        const uint32_t ofs = readU32(datain, kFirstPdbRecord + static_cast<int>(i) * 8) - 8u * removedCount;
        const uint32_t flg = readU32(datain, kFirstPdbRecord + static_cast<int>(i) * 8 + 4);
        appendU32(out, ofs);
        appendU32(out, flg);
    }
    for (uint32_t i = lastsec + 1; i < nsec; ++i) {
        const uint32_t ofs = readU32(datain, kFirstPdbRecord + static_cast<int>(i) * 8) - dif;
        const uint32_t flg = 2u * (i - removedCount);
        appendU32(out, ofs);
        appendU32(out, flg);
    }
    const int64_t lpad = static_cast<int64_t>(newStart) - static_cast<int64_t>(kFirstPdbRecord + 8 * newNsec);
    if (lpad > 0) out.append(QByteArray(static_cast<qsizetype>(lpad), '\0'));
    out.append(datain.constData() + zeroStart, static_cast<qsizetype>(firstStart - zeroStart));
    out.append(datain.constData() + lastEnd, datain.size() - static_cast<qsizetype>(lastEnd));
    return out;
}

QByteArray insertSectionRange(const QByteArray& src, uint32_t firstsec, uint32_t lastsec,
                              const QByteArray& target, uint32_t targetsec) {
    if (src.size() < kFirstPdbRecord || target.size() < kFirstPdbRecord) return {};
    const uint16_t nsec = readU16(target, kNumberOfPdbRecords);
    const uint16_t srcNsec = readU16(src, kNumberOfPdbRecords);
    if (firstsec > lastsec || lastsec >= srcNsec || targetsec > nsec) return {};
    uint32_t zeroStart = 0, zeroEnd = 0;
    uint32_t insStart = 0, dummy = 0;
    uint32_t srcStart = 0, srcEnd = 0;
    if (!getSecAddr(target, 0, zeroStart, zeroEnd)) return {};
    if (targetsec == nsec) {
        insStart = static_cast<uint32_t>(target.size());
    } else if (!getSecAddr(target, targetsec, insStart, dummy)) {
        return {};
    }
    if (!getSecAddr(src, firstsec, srcStart, dummy) || !getSecAddr(src, lastsec, dummy, srcEnd)) {
        return {};
    }
    if (insStart < zeroStart || srcEnd < srcStart || (lastsec - firstsec + 1) > (0xFFFFu - nsec)) return {};

    const uint32_t nins = lastsec - firstsec + 1;
    const uint16_t newNsec = static_cast<uint16_t>(nsec + nins);
    const uint32_t newStart = zeroStart + 8u * nins;
    const uint32_t dif = srcEnd - srcStart;

    QByteArray out;
    out.reserve(target.size() + static_cast<qsizetype>(dif) + static_cast<qsizetype>(8u * nins) + 16);
    out.append(target.constData(), kUniqueIdSeed);
    appendU32(out, 2u * newNsec + 1u);
    out.append(target.constData() + kUniqueIdSeed + 4, kNumberOfPdbRecords - (kUniqueIdSeed + 4));
    appendU16(out, newNsec);

    for (uint32_t i = 0; i < targetsec; ++i) {
        const uint32_t ofs = readU32(target, kFirstPdbRecord + static_cast<int>(i) * 8) + 8u * nins;
        const uint32_t flg = readU32(target, kFirstPdbRecord + static_cast<int>(i) * 8 + 4);
        appendU32(out, ofs);
        appendU32(out, flg);
    }
    for (uint32_t i = 0; i < nins; ++i) {
        uint32_t isrcStart = 0, isrcEnd = 0;
        if (!getSecAddr(src, firstsec + i, isrcStart, isrcEnd)) return {};
        if (isrcStart < srcStart || isrcEnd < isrcStart) return {};
        const uint32_t ofsNew = insStart + (isrcStart - srcStart) + 8u * nins;
        const uint32_t flgNew = 2u * (targetsec + i);
        appendU32(out, ofsNew);
        appendU32(out, flgNew);
    }
    for (uint32_t i = targetsec; i < nsec; ++i) {
        const uint32_t ofs = readU32(target, kFirstPdbRecord + static_cast<int>(i) * 8) + dif + 8u * nins;
        const uint32_t flg = 2u * (i + nins);
        appendU32(out, ofs);
        appendU32(out, flg);
    }
    const int64_t lpad = static_cast<int64_t>(newStart) - static_cast<int64_t>(kFirstPdbRecord + 8 * newNsec);
    if (lpad > 0) out.append(QByteArray(static_cast<qsizetype>(lpad), '\0'));
    out.append(target.constData() + zeroStart, static_cast<qsizetype>(insStart - zeroStart));
    out.append(src.constData() + srcStart, static_cast<qsizetype>(srcEnd - srcStart));
    out.append(target.constData() + insStart, target.size() - static_cast<qsizetype>(insStart));
    return out;
}

bool getExthParams(const QByteArray& rec0, uint32_t& ebase, uint32_t& elen, uint32_t& ecnt) {
    if (rec0.size() < kMobiHeaderLength + 4) return false;
    ebase = kMobiHeaderBase + readU32(rec0, kMobiHeaderLength);
    if (static_cast<qsizetype>(ebase + 12) > rec0.size()) return false;
    if (rec0.mid(static_cast<qsizetype>(ebase), 4) != "EXTH") return false;
    elen = readU32(rec0, static_cast<int>(ebase + 4));
    ecnt = readU32(rec0, static_cast<int>(ebase + 8));
    return true;
}

std::vector<QByteArray> readExth(const QByteArray& rec0, uint32_t targetId) {
    std::vector<QByteArray> values;
    uint32_t ebase = 0, elen = 0, ecnt = 0;
    if (!getExthParams(rec0, ebase, elen, ecnt)) return values;
    uint32_t pos = ebase + 12;
    for (uint32_t i = 0; i < ecnt; ++i) {
        if (static_cast<qsizetype>(pos + 8) > rec0.size()) break;
        const uint32_t id = readU32(rec0, static_cast<int>(pos));
        const uint32_t sz = readU32(rec0, static_cast<int>(pos + 4));
        if (sz < 8 || static_cast<qsizetype>(pos + sz) > rec0.size()) break;
        if (id == targetId) {
            values.push_back(rec0.mid(static_cast<qsizetype>(pos + 8), static_cast<qsizetype>(sz - 8)));
        }
        pos += sz;
    }
    return values;
}

QByteArray writeExth(const QByteArray& rec0, uint32_t targetId, const QByteArray& payload) {
    uint32_t ebase = 0, elen = 0, ecnt = 0;
    if (!getExthParams(rec0, ebase, elen, ecnt)) return rec0;
    uint32_t pos = ebase + 12;
    for (uint32_t i = 0; i < ecnt; ++i) {
        if (static_cast<qsizetype>(pos + 8) > rec0.size()) break;
        const uint32_t id = readU32(rec0, static_cast<int>(pos));
        const uint32_t sz = readU32(rec0, static_cast<int>(pos + 4));
        if (sz < 8 || static_cast<qsizetype>(pos + sz) > rec0.size()) break;
        if (id == targetId) {
            const uint32_t newSz = static_cast<uint32_t>(payload.size() + 8);
            const int64_t dif = static_cast<int64_t>(newSz) - static_cast<int64_t>(sz);
            QByteArray headerCopy = rec0;
            if (dif != 0) {
                const uint32_t oldTitleOfs = readU32(headerCopy, kTitleOffset);
                writeU32InPlace(headerCopy, kTitleOffset, static_cast<uint32_t>(static_cast<int64_t>(oldTitleOfs) + dif));
            }
            QByteArray out;
            out.reserve(rec0.size() + static_cast<qsizetype>(dif));
            out.append(headerCopy.constData(), static_cast<qsizetype>(ebase + 4));
            appendU32(out, static_cast<uint32_t>(static_cast<int64_t>(elen) + dif));
            appendU32(out, ecnt);
            out.append(rec0.constData() + ebase + 12, static_cast<qsizetype>(pos + 4 - (ebase + 12)));
            appendU32(out, newSz);
            out.append(payload);
            out.append(rec0.constData() + pos + sz, rec0.size() - static_cast<qsizetype>(pos + sz));
            return out;
        }
        pos += sz;
    }
    return rec0;
}

QByteArray delExthFirst(const QByteArray& rec0, uint32_t targetId) {
    uint32_t ebase = 0, elen = 0, ecnt = 0;
    if (!getExthParams(rec0, ebase, elen, ecnt)) return rec0;
    uint32_t pos = ebase + 12;
    for (uint32_t i = 0; i < ecnt; ++i) {
        if (static_cast<qsizetype>(pos + 8) > rec0.size()) break;
        const uint32_t id = readU32(rec0, static_cast<int>(pos));
        const uint32_t sz = readU32(rec0, static_cast<int>(pos + 4));
        if (sz < 8 || static_cast<qsizetype>(pos + sz) > rec0.size()) break;
        if (id == targetId) {
            QByteArray tmp = rec0;
            const uint32_t oldTitleOfs = readU32(tmp, kTitleOffset);
            writeU32InPlace(tmp, kTitleOffset, oldTitleOfs - sz);
            tmp.remove(static_cast<qsizetype>(pos), static_cast<qsizetype>(sz));
            QByteArray out;
            out.reserve(tmp.size());
            out.append(tmp.constData(), static_cast<qsizetype>(ebase + 4));
            appendU32(out, elen - sz);
            appendU32(out, ecnt - 1);
            out.append(tmp.constData() + ebase + 12, tmp.size() - static_cast<qsizetype>(ebase + 12));
            return out;
        }
        pos += sz;
    }
    return rec0;
}

} // namespace

bool MobiSplitter::extractKf8(const QByteArray& datain, QByteArray& outAzw3, QString* errorOut) {
    if (datain.size() < kFirstPdbRecord) {
        if (errorOut) *errorOut = QStringLiteral("输入 MOBI 数据过短");
        return false;
    }
    const QByteArray rec0 = readSection(datain, 0);
    // 260 bytes are required before touching kDatpIndex (256) below.
    if (rec0.size() < 260) {
        if (errorOut) *errorOut = QStringLiteral("无效的 PalmDB Record 0");
        return false;
    }

    const uint32_t ver = readU32(rec0, kMobiVersion);
    if (ver == 8) {
        // Already standalone KF8
        outAzw3 = datain;
        return true;
    }

    const auto exth121 = readExth(rec0, 121);
    if (exth121.empty() || exth121[0].size() < 4) {
        if (errorOut) *errorOut = QStringLiteral("未找到 EXTH 121 (KF8 boundary)，并非双格式 KindleGen 文件");
        return false;
    }
    const uint32_t kf8Boundary = readU32(exth121[0], 0);
    if (kf8Boundary == 0xFFFFFFFFu || kf8Boundary == 0) {
        if (errorOut) *errorOut = QStringLiteral("无效的 KF8 边界偏移");
        return false;
    }

    const uint16_t totalRecords = readU16(datain, kNumberOfPdbRecords);
    if (kf8Boundary >= totalRecords) {
        if (errorOut) *errorOut = QStringLiteral("KF8 边界超出 Record 数量");
        return false;
    }

    uint32_t kfrec0Start = 0, kfrec0End = 0;
    if (!getSecAddr(datain, kf8Boundary, kfrec0Start, kfrec0End)) {
        if (errorOut) *errorOut = QStringLiteral("KF8 Record 0 地址无效");
        return false;
    }
    const QByteArray kfrec0Init = datain.mid(static_cast<qsizetype>(kfrec0Start),
                                             static_cast<qsizetype>(kfrec0End - kfrec0Start));
    if (kfrec0Init.size() < 260) {
        if (errorOut) *errorOut = QStringLiteral("KF8 Record 0 读取失败");
        return false;
    }

    const uint32_t firstImage = readU32(rec0, kFirstRescRecord);
    uint32_t lastImage = readU16(rec0, kLastContentIndex);
    if (lastImage == 0xFFFFu) {
        const uint32_t candidates[] = {
            readU32(rec0, kFcisIndex),
            readU32(rec0, kFlisIndex),
            readU32(rec0, kDatpIndex),
            readU32(rec0, kHuffTblOff),
        };
        for (uint32_t n : candidates) {
            if (n > 0 && n < lastImage) {
                lastImage = n - 1;
            }
        }
    }
    if (lastImage < firstImage) {
        if (errorOut) *errorOut = QStringLiteral("无法定位共享图像资源区段");
        return false;
    }

    // Build standalone KF8 (mobi8); kf8Boundary was already validated as 0 < kf8Boundary < totalRecords.
    QByteArray result8 = deleteSectionRange(datain, 0, kf8Boundary - 1);
    if (result8.isEmpty()) {
        if (errorOut) *errorOut = QStringLiteral("切除前置 MOBI 区段失败");
        return false;
    }
    const uint32_t srcNsec = readU16(datain, kNumberOfPdbRecords);
    if (firstImage > lastImage || lastImage >= srcNsec) {
        if (errorOut) *errorOut = QStringLiteral("共享图像资源区段越界");
        return false;
    }
    const uint32_t targetResc = readU32(kfrec0Init, kFirstRescRecord);
    if (targetResc > readU16(result8, kNumberOfPdbRecords)) {
        if (errorOut) *errorOut = QStringLiteral("KF8 资源插入点越界");
        return false;
    }
    result8 = insertSectionRange(datain, firstImage, lastImage, result8, targetResc);
    if (result8.isEmpty()) {
        if (errorOut) *errorOut = QStringLiteral("插入共享图像资源失败");
        return false;
    }

    QByteArray kfrec0 = readSection(result8, 0);
    // 260 bytes are required before touching kDatpIndex (256) or the 0x80 flag word.
    if (kfrec0.size() < 260) {
        if (errorOut) *errorOut = QStringLiteral("重排后的 KF8 Record 0 无效");
        return false;
    }
    // Keep only the last EXTH 116 StartOffset
    auto starts = readExth(kfrec0, 116);
    for (size_t k = starts.size(); k > 1; --k) {
        kfrec0 = delExthFirst(kfrec0, 116);
    }

    // Update EXTH 125 resource count
    const uint32_t resCount = lastImage - firstImage + 1;
    QByteArray countBytes;
    appendU32(countBytes, resCount);
    kfrec0 = writeExth(kfrec0, 125, countBytes);

    // Adjust bit flags at 0x80
    uint32_t fval = readU32(kfrec0, 0x80);
    fval = (fval & 0x1FFFu) | 0x0800u;
    writeU32InPlace(kfrec0, 0x80, fval);

    // Shift index pointers affected by inserted image records
    const int shiftOffsets[] = {kKf8FdstIndex, kFcisIndex, kFlisIndex, kDatpIndex, kHuffTblOff};
    for (int ofs : shiftOffsets) {
        if (ofs + 4 <= kfrec0.size()) {
            const uint32_t n = readU32(kfrec0, ofs);
            if (n != 0xFFFFFFFFu) {
                writeU32InPlace(kfrec0, ofs, n + resCount);
            }
        }
    }

    result8 = writeSection(result8, 0, kfrec0);
    if (result8.isEmpty()) {
        if (errorOut) *errorOut = QStringLiteral("回写 KF8 Record 0 失败");
        return false;
    }
    outAzw3 = std::move(result8);
    return true;
}

bool MobiSplitter::extractKf8File(const QString& inputMobiPath, const QString& outputAzw3Path, QString* errorOut) {
    QFile in(inputMobiPath);
    if (!in.open(QIODevice::ReadOnly)) {
        if (errorOut) *errorOut = QStringLiteral("无法读取 MOBI 文件：%1").arg(inputMobiPath);
        return false;
    }
    const QByteArray raw = in.readAll();
    in.close();

    QByteArray kf8;
    if (!extractKf8(raw, kf8, errorOut)) {
        return false;
    }

    QFile out(outputAzw3Path);
    if (!out.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
        if (errorOut) *errorOut = QStringLiteral("无法写入 AZW3 文件：%1").arg(outputAzw3Path);
        return false;
    }
    const qint64 written = out.write(kf8);
    out.close();
    if (written != kf8.size()) {
        if (errorOut) *errorOut = QStringLiteral("写入 AZW3 不完整");
        return false;
    }
    return true;
}

} // namespace inkdesk
