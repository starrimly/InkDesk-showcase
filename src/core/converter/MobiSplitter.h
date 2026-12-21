#pragma once

#include <QByteArray>
#include <QString>

namespace inkdesk {

// Pure C++20 PalmDB / KF8 splitter matching KindleUnpack / mobi_split.getResult8().
// Extracts standalone KF8 (AZW3) from KindleGen dual-format MOBI output.
class MobiSplitter {
public:
    static bool extractKf8(const QByteArray& mobiData, QByteArray& outAzw3, QString* errorOut = nullptr);
    static bool extractKf8File(const QString& inputMobiPath, const QString& outputAzw3Path, QString* errorOut = nullptr);
};

} // namespace inkdesk
