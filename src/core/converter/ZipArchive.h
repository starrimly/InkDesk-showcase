#pragma once

#include <QByteArray>
#include <QString>
#include <QStringList>
#include <memory>

class QZipReader;
class QZipWriter;

namespace inkdesk {

class ZipArchive {
public:
    ZipArchive();
    ~ZipArchive();

    bool openRead(const QString& filePath);
    bool openWrite(const QString& filePath);
    void close();

    QStringList entries() const;
    bool contains(const QString& entryPath) const;
    QByteArray readFile(const QString& entryPath) const;

    bool writeFile(const QString& entryPath, const QByteArray& data, bool compress = true);

private:
    std::unique_ptr<QZipReader> m_reader;
    std::unique_ptr<QZipWriter> m_writer;
    QStringList m_cachedEntries;
};

} // namespace inkdesk
