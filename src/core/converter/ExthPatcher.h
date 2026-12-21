#pragma once

#include <QString>
#include <cstdint>

namespace inkdesk {

struct ExthInfo {
    bool valid = false;
    QString cdetype;     // EXTH 501 ("PDOC" / "EBOK")
    QString title;       // EXTH 503
    QString asin;        // EXTH 113
    QString language;    // EXTH 524
    QString writingMode; // EXTH 525 ("vertical-rl" etc.)
    qint64 coverOffset = -1; // EXTH 201
    qint64 thumbOffset = -1; // EXTH 202
};

class ExthPatcher {
public:
    static ExthInfo inspectFile(const QString& azw3Path);
    static bool patchPdoc(const QString& azw3Path, QString* errorOut = nullptr);
};

} // namespace inkdesk
