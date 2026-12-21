#pragma once

#include <QFileSystemWatcher>
#include <QTimer>

namespace inkdesk {

// Only armed while the statistics page is open. Watch directory entries as
// well as the DB itself, since Calibre may replace the file or create a WAL.
class LibraryWatch : public QObject {
    Q_OBJECT
public:
    LibraryWatch();
    void start(const QString& calibreRoot, const QStringList& mangaFolders);
    void setMangaFolders(const QStringList& folders);
    void stop();

signals:
    void booksChanged();
    void mangaChanged();

private:
    void watchDatabase();

    QFileSystemWatcher* m_books = nullptr;
    QFileSystemWatcher* m_manga = nullptr;
    QString m_root;
    QTimer m_booksTimer, m_mangaTimer;
};

} // namespace inkdesk
