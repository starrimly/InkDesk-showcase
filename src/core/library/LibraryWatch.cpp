#include "core/library/LibraryWatch.h"
#include <QDir>
#include <QFileInfo>
#include <QSet>

namespace inkdesk {

LibraryWatch::LibraryWatch() {
    for (auto* timer : {&m_booksTimer, &m_mangaTimer}) {
        timer->setSingleShot(true);
        timer->setInterval(650);
    }
    connect(&m_booksTimer, &QTimer::timeout, this, [this]() {
        watchDatabase();
        emit booksChanged();
    });
    connect(&m_mangaTimer, &QTimer::timeout, this, &LibraryWatch::mangaChanged);
}

void LibraryWatch::start(const QString& calibreRoot, const QStringList& mangaFolders) {
    stop();
    m_root = QDir::fromNativeSeparators(calibreRoot);
    m_books = new QFileSystemWatcher(this);
    m_manga = new QFileSystemWatcher(this);
    connect(m_books, &QFileSystemWatcher::fileChanged, this, [this]() { m_booksTimer.start(); });
    connect(m_books, &QFileSystemWatcher::directoryChanged, this, [this]() { m_booksTimer.start(); });
    connect(m_manga, &QFileSystemWatcher::directoryChanged, this, [this]() { m_mangaTimer.start(); });
    watchDatabase();
    setMangaFolders(mangaFolders);
}

void LibraryWatch::watchDatabase() {
    if (!m_books || m_root.isEmpty()) return;
    const QString db = QDir(m_root).filePath(QStringLiteral("metadata.db"));
    if (m_books->directories().isEmpty() && QDir(m_root).exists()) m_books->addPath(m_root);
    for (const auto& file : {db, db + QStringLiteral("-wal")})
        if (!m_books->files().contains(file) && QFileInfo::exists(file)) m_books->addPath(file);
}

void LibraryWatch::setMangaFolders(const QStringList& folders) {
    if (!m_manga) return;
    const auto current = m_manga->directories();
    QSet<QString> old(current.begin(), current.end());
    QSet<QString> next(folders.begin(), folders.end());
    const auto removed = (old - next).values();
    const auto added = (next - old).values();
    if (!removed.isEmpty()) m_manga->removePaths(removed);
    if (!added.isEmpty()) m_manga->addPaths(added);
}

void LibraryWatch::stop() {
    m_booksTimer.stop();
    m_mangaTimer.stop();
    delete m_books;
    delete m_manga;
    m_books = m_manga = nullptr;
}

} // namespace inkdesk
