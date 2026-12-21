#pragma once

#include "core/converter/MangaPipeline.h"

namespace inkdesk {

class BookPipeline {
public:
    static bool detectVerticalEpub(const QString& epubPath);
    static bool injectVerticalWritingMode(const QString& srcEpubPath,
                                          const QString& dstEpubPath,
                                          QString* errorOut = nullptr);

    static ConvertResult convert(const ConvertRequest& req,
                                 const AppConfig& config,
                                 const ConvertProgressFn& onProgress,
                                 const std::atomic<bool>& cancelled);
};

} // namespace inkdesk
