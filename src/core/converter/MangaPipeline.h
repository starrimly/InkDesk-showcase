#pragma once

#include "core/AppConfig.h"
#include "core/converter/ExthPatcher.h"
#include <QImage>
#include <QString>
#include <atomic>
#include <functional>

namespace inkdesk {

using ConvertProgressFn = std::function<void(int percent, const QString& stage)>;

struct ConvertRequest {
    QString sourcePath;
    QString outputPath;
    QString title;
    QString author;
    QString series;
    int seriesIndex = -1; // < 0 means none
    QString tag;          // e.g. "漫畫" / "輕小說" / "文字書" / "學習資料"
    bool rtl = true;
    bool verticalLayout = false;
    int mangaJpegQuality = 80;
    PdfImportMode pdfMode = PdfImportMode::VectorCrop;
};

struct ConvertResult {
    bool ok = false;
    QString outputPath;
    qint64 outputSizeBytes = 0;
    int pageCount = 0;
    ExthInfo exth;
    QString note;
    QString error;
};

class MangaPipeline {
public:
    static constexpr int kScreenW = 1264;
    static constexpr int kScreenH = 1680;

    static QByteArray processPageImage(const QByteArray& rawImageData, int jpegQuality = 80);
    static QImage trimWhiteMargins(const QImage& grayImg);

    static ConvertResult convert(const ConvertRequest& req,
                                 const AppConfig& config,
                                 const ConvertProgressFn& onProgress,
                                 const std::atomic<bool>& cancelled);
};

} // namespace inkdesk
