#pragma once

#include "core/converter/MangaPipeline.h"

namespace inkdesk {

class PdfOptimizer {
public:
    static ConvertResult process(const ConvertRequest& req,
                                 const AppConfig& config,
                                 const ConvertProgressFn& onProgress,
                                 const std::atomic<bool>& cancelled);
};

} // namespace inkdesk
