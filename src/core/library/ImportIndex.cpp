#include "core/library/ImportIndex.h"
#include "core/AppConfig.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QMutexLocker>
#include <QSaveFile>

namespace inkdesk {

static QString normalizeKey(const QString& key) {
    QString s = QDir::cleanPath(key).replace(QLatin1Char('/'), QLatin1Char('\\')).toLower();
    while (s.startsWith(QStringLiteral(".\\"))) s.remove(0, 2);
    return s;
}

ImportIndex::ImportIndex(QString indexFilePath)
    : m_path(indexFilePath.isEmpty() ? AppConfig::importIndexFilePath() : std::move(indexFilePath)) {}

bool ImportIndex::load() {
    QMutexLocker lock(&m_mutex);
    m_bySource.clear();
    m_outputNames.clear();

    QFile f(m_path);
    if (!f.exists() || !f.open(QIODevice::ReadOnly)) {
        return false;
    }
    const QJsonDocument doc = QJsonDocument::fromJson(f.readAll());
    if (!doc.isObject() || !doc.object().value(QStringLiteral("records")).isArray()) return false;

    const QJsonArray arr = doc.object().value(QStringLiteral("records")).toArray();
    for (const QJsonValue& v : arr) {
        const QJsonObject o = v.toObject();
        ImportRecord r;
        r.sourceKey = normalizeKey(o.value(QStringLiteral("sourceKey")).toString());
        r.outputName = o.value(QStringLiteral("outputName")).toString();
        r.outputSize = o.value(QStringLiteral("outputSize")).toInteger();
        r.importedAt = QDateTime::fromString(o.value(QStringLiteral("importedAt")).toString(), Qt::ISODate);
        if (!r.sourceKey.isEmpty()) {
            m_bySource.insert(r.sourceKey, r);
        }
        if (!r.outputName.isEmpty()) {
            m_outputNames.insert(r.outputName.toLower());
        }
    }
    return true;
}

bool ImportIndex::save() const {
    QMutexLocker lock(&m_mutex);
    QFileInfo fi(m_path);
    QDir().mkpath(fi.absolutePath());

    QJsonArray arr;
    for (const ImportRecord& r : m_bySource) {
        QJsonObject o;
        o.insert(QStringLiteral("sourceKey"), r.sourceKey);
        o.insert(QStringLiteral("outputName"), r.outputName);
        o.insert(QStringLiteral("outputSize"), r.outputSize);
        o.insert(QStringLiteral("importedAt"), r.importedAt.toString(Qt::ISODate));
        arr.append(o);
    }
    QJsonObject root;
    root.insert(QStringLiteral("version"), 1);
    root.insert(QStringLiteral("records"), arr);

    QSaveFile f(m_path);
    const QByteArray data = QJsonDocument(root).toJson(QJsonDocument::Indented);
    return f.open(QIODevice::WriteOnly) && f.write(data) == data.size() && f.commit();
}

int ImportIndex::importLegacyJson(const QString& legacyImportedJsonPath) {
    QFile f(legacyImportedJsonPath);
    if (!f.open(QIODevice::ReadOnly)) return 0;
    const QJsonDocument doc = QJsonDocument::fromJson(f.readAll());
    if (!doc.isObject()) return 0;

    QMutexLocker lock(&m_mutex);
    int added = 0;
    const QJsonObject root = doc.object();

    QHash<QString, QString> relToOut;
    for (const QJsonValue& v : root.value(QStringLiteral("outputs")).toArray()) {
        const QJsonObject o = v.toObject();
        const QString rel = normalizeKey(o.value(QStringLiteral("rel")).toString());
        const QString out = o.value(QStringLiteral("out")).toString();
        if (!rel.isEmpty() && !out.isEmpty()) {
            relToOut.insert(rel, out);
        }
    }

    for (const QJsonValue& v : root.value(QStringLiteral("imported")).toArray()) {
        const QString key = normalizeKey(v.toString());
        if (key.isEmpty() || m_bySource.contains(key)) continue;
        ImportRecord r;
        r.sourceKey = key;
        r.outputName = relToOut.value(key);
        r.importedAt = QDateTime::currentDateTime();
        m_bySource.insert(key, r);
        if (!r.outputName.isEmpty()) {
            m_outputNames.insert(r.outputName.toLower());
        }
        added++;
    }
    for (auto it = relToOut.constBegin(); it != relToOut.constEnd(); ++it) {
        if (!it.value().isEmpty()) {
            m_outputNames.insert(it.value().toLower());
        }
    }
    return added;
}

bool ImportIndex::isImported(const QString& sourceKey) const {
    QMutexLocker lock(&m_mutex);
    return m_bySource.contains(normalizeKey(sourceKey));
}

bool ImportIndex::hasOutputFile(const QString& outputName) const {
    QMutexLocker lock(&m_mutex);
    return !outputName.isEmpty() && m_outputNames.contains(outputName.toLower());
}

void ImportIndex::markImported(const QString& sourceKey, const QString& outputName, qint64 outputSize) {
    QMutexLocker lock(&m_mutex);
    const QString k = normalizeKey(sourceKey);
    ImportRecord r;
    r.sourceKey = k;
    r.outputName = outputName;
    r.outputSize = outputSize;
    r.importedAt = QDateTime::currentDateTime();
    m_bySource.insert(k, r);
    if (!outputName.isEmpty()) {
        m_outputNames.insert(outputName.toLower());
    }
}

void ImportIndex::unmark(const QString& sourceKey) {
    QMutexLocker lock(&m_mutex);
    const QString k = normalizeKey(sourceKey);
    if (m_bySource.contains(k)) {
        const QString out = m_bySource.value(k).outputName;
        m_bySource.remove(k);
        if (!out.isEmpty()) m_outputNames.remove(out.toLower());
    }
}

int ImportIndex::count() const {
    QMutexLocker lock(&m_mutex);
    return m_bySource.size();
}

QVector<ImportRecord> ImportIndex::allRecords() const {
    QMutexLocker lock(&m_mutex);
    return m_bySource.values().toVector();
}

} // namespace inkdesk
