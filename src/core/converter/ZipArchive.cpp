#include "core/converter/ZipArchive.h"

#include <QtCore/private/qzipreader_p.h>
#include <QtCore/private/qzipwriter_p.h>

namespace inkdesk {

ZipArchive::ZipArchive() = default;

ZipArchive::~ZipArchive() {
    close();
}

bool ZipArchive::openRead(const QString& filePath) {
    close();
    m_reader = std::make_unique<QZipReader>(filePath, QIODevice::ReadOnly);
    if (!m_reader->isReadable()) {
        m_reader.reset();
        return false;
    }
    m_cachedEntries.clear();
    const auto infos = m_reader->fileInfoList();
    m_cachedEntries.reserve(infos.size());
    for (const auto& fi : infos) {
        if (fi.isFile) {
            m_cachedEntries.append(fi.filePath);
        }
    }
    return true;
}

bool ZipArchive::openWrite(const QString& filePath) {
    close();
    m_writer = std::make_unique<QZipWriter>(filePath, QIODevice::WriteOnly | QIODevice::Truncate);
    if (!m_writer->isWritable()) {
        m_writer.reset();
        return false;
    }
    return true;
}

void ZipArchive::close() {
    if (m_reader) {
        m_reader->close();
        m_reader.reset();
    }
    if (m_writer) {
        m_writer->close();
        m_writer.reset();
    }
    m_cachedEntries.clear();
}

QStringList ZipArchive::entries() const {
    return m_cachedEntries;
}

bool ZipArchive::contains(const QString& entryPath) const {
    return m_cachedEntries.contains(entryPath);
}

QByteArray ZipArchive::readFile(const QString& entryPath) const {
    if (!m_reader) return {};
    return m_reader->fileData(entryPath);
}

bool ZipArchive::writeFile(const QString& entryPath, const QByteArray& data, bool compress) {
    if (!m_writer) return false;
    m_writer->setCompressionPolicy(compress ? QZipWriter::AutoCompress : QZipWriter::NeverCompress);
    m_writer->addFile(entryPath, data);
    return m_writer->status() == QZipWriter::NoError;
}

} // namespace inkdesk
