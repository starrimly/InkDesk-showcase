#pragma once

#include "core/AppConfig.h"
#include "core/library/BookModels.h"
#include <QString>
#include <QVector>

namespace inkdesk {

struct CalibreOpResult {
    bool ok = false;
    QString message;
    qint64 addedId = -1;
};

class CalibreRepository {
public:
    explicit CalibreRepository(AppConfig config);

    void setConfig(const AppConfig& config);
    QVector<BookRecord> loadBooks(QString* errorOut = nullptr) const;
    static bool isCalibreGuiRunning();

    CalibreOpResult addBook(const QString& filePath,
                            const QString& title = {},
                            const QString& authors = {},
                            const QString& series = {},
                            double seriesIndex = -1.0,
                            const QStringList& tags = {}) const;

    CalibreOpResult updateMetadata(qint64 calibreId,
                                   const QString& title,
                                   const QString& authors,
                                   const QString& series,
                                   double seriesIndex,
                                   const QStringList& tags) const;

    CalibreOpResult removeBooks(const QVector<qint64>& calibreIds) const;

private:
    CalibreOpResult runCalibreDb(const QStringList& args) const;

    AppConfig m_config;
};

} // namespace inkdesk
