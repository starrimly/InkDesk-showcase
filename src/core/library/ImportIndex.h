#pragma once

#include "core/library/BookModels.h"
#include <QHash>
#include <QMutex>
#include <QString>

namespace inkdesk {

class ImportIndex {
public:
    explicit ImportIndex(QString indexFilePath = QString());

    bool load();
    bool save() const;
    int importLegacyJson(const QString& legacyImportedJsonPath);

    bool isImported(const QString& sourceKey) const;
    bool hasOutputFile(const QString& outputName) const;
    void markImported(const QString& sourceKey, const QString& outputName, qint64 outputSize);
    void unmark(const QString& sourceKey);

    int count() const;
    QVector<ImportRecord> allRecords() const;

private:
    QString m_path;
    mutable QMutex m_mutex;
    QHash<QString, ImportRecord> m_bySource;
    QSet<QString> m_outputNames;
};

} // namespace inkdesk
