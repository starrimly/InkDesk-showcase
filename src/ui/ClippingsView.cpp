#include "ui/ClippingsView.h"
#include "core/device/WpdTransport.h"
#include "theme/ThemeManager.h"
#include "ui/DashboardView.h"

#include <QApplication>
#include <QClipboard>
#include <QCoreApplication>
#include <QDir>
#include <QTemporaryDir>
#include <QFile>
#include <QFileDialog>
#include <QFileInfo>
#include <QFrame>
#include <QHBoxLayout>
#include <QMetaObject>
#include <QPointer>
#include <QTextStream>
#include <QtConcurrent>

namespace inkdesk {

namespace {

// One lightweight read-only card for a single clipping.
QWidget* makeClippingCard(const KindleClipping& clip, QWidget* parent) {
    auto* card = new GlowCard(parent);
    card->setInteractive(false);
    card->setRadius(12);

    auto* ly = new QVBoxLayout(card);
    ly->setContentsMargins(14, 10, 14, 12);
    ly->setSpacing(8);

    auto* head = new QHBoxLayout();
    head->setSpacing(8);
    auto* kindBadge = new TagBadge(
        clip.isNote ? QStringLiteral("笔记") : QStringLiteral("标注"),
        clip.isNote ? TagBadge::Tone::Accent : TagBadge::Tone::Neutral,
        card);
    head->addWidget(kindBadge, 0, Qt::AlignVCenter);

    auto* loc = new QLabel(clip.locationLabel, card);
    loc->setFont(ThemeManager::monoFont(11));
    loc->setProperty("tone", QStringLiteral("secondary"));
    head->addWidget(loc, 1, Qt::AlignVCenter);

    auto* time = new QLabel(clip.addedAt, card);
    time->setFont(ThemeManager::monoFont(11));
    time->setProperty("tone", QStringLiteral("muted"));
    head->addWidget(time, 0, Qt::AlignVCenter);
    ly->addLayout(head);

    auto* body = new QLabel(clip.content, card);
    body->setFont(ThemeManager::uiFont(13));
    body->setWordWrap(true);
    body->setTextInteractionFlags(Qt::TextSelectableByMouse);
    body->setProperty("tone", QStringLiteral("secondary"));
    ly->addWidget(body);

    auto* foot = new QHBoxLayout();
    foot->addStretch(1);
    auto* copyBtn = new GlowButton(QStringLiteral("复制该条"), GlowButton::Variant::Ghost, card);
    copyBtn->setIconId(icons::IconId::Check);
    QObject::connect(copyBtn, &GlowButton::clicked, card, [clip]() {
        QApplication::clipboard()->setText(clip.content);
        ToastBanner::post(QApplication::activeWindow(), QStringLiteral("已复制该条摘录"));
    });
    foot->addWidget(copyBtn);
    ly->addLayout(foot);

    return card;
}

} // namespace

ClippingsView::ClippingsView(QWidget* parent) : QWidget(parent) {
    buildUi();
    setClippings({});
}

void ClippingsView::buildUi() {
    auto* root = new QVBoxLayout(this);
    root->setContentsMargins(26, 22, 26, 20);
    root->setSpacing(12);

    // ---------------- Title bar ----------------
    auto* titleRow = new QHBoxLayout();
    titleRow->setSpacing(12);
    auto* titleGlyph = new GlyphIcon(icons::IconId::Quote, 22, this);
    auto* title = new QLabel(QStringLiteral("Kindle 书摘整理"), this);
    title->setFont(ThemeManager::displayFont(24, QFont::DemiBold));
    titleRow->addWidget(titleGlyph, 0, Qt::AlignVCenter);
    titleRow->addWidget(title, 1);
    m_statsLabel = new QLabel(this);
    m_statsLabel->setFont(ThemeManager::monoFont(12));
    m_statsLabel->setProperty("tone", QStringLiteral("muted"));
    titleRow->addWidget(m_statsLabel, 0, Qt::AlignVCenter);
    root->addLayout(titleRow);

    // ---------------- Action buttons ----------------
    auto* btnRow = new QHBoxLayout();
    btnRow->setSpacing(8);

    auto* readBtn = new GlowButton(QStringLiteral("从 KPW6 读取"),
                                   GlowButton::Variant::Primary, this);
    readBtn->setIconId(icons::IconId::Download);
    connect(readBtn, &GlowButton::clicked, this, [this]() { readFromDeviceAsync(); });

    auto* openBtn = new GlowButton(QStringLiteral("打开本地文件"),
                                   GlowButton::Variant::Subtle, this);
    openBtn->setIconId(icons::IconId::Folder);
    connect(openBtn, &GlowButton::clicked, this, [this]() {
        const QString path = QFileDialog::getOpenFileName(
            this, QStringLiteral("选择 My Clippings.txt"), QString(),
            QStringLiteral("Kindle 书摘 (*.txt);;所有文件 (*)"));
        if (path.isEmpty()) return;
        QString err;
        if (loadFromFile(path, &err)) {
            emit toastRequested(QStringLiteral("已载入 %1 条书摘").arg(m_clippings.size()));
        } else {
            emit toastRequested(err.isEmpty() ? QStringLiteral("解析失败") : err, true);
        }
    });

    auto* exportOneBtn = new GlowButton(QStringLiteral("导出当前书 Markdown"),
                                        GlowButton::Variant::Ghost, this);
    exportOneBtn->setIconId(icons::IconId::Send);
    connect(exportOneBtn, &GlowButton::clicked, this, [this]() { exportMarkdownAsync(true); });

    auto* exportAllBtn = new GlowButton(QStringLiteral("导出全部 Markdown"),
                                        GlowButton::Variant::Ghost, this);
    exportAllBtn->setIconId(icons::IconId::Grid);
    connect(exportAllBtn, &GlowButton::clicked, this, [this]() { exportMarkdownAsync(false); });

    btnRow->addWidget(readBtn);
    btnRow->addWidget(openBtn);
    btnRow->addWidget(exportOneBtn);
    btnRow->addWidget(exportAllBtn);
    btnRow->addStretch(1);
    root->addLayout(btnRow);

    // ---------------- Search box (130ms single-shot debounce) ----------------
    m_searchEdit = new QLineEdit(this);
    m_searchEdit->setPlaceholderText(QStringLiteral("搜索书名 / 作者 / 摘录正文"));
    m_searchEdit->setClearButtonEnabled(true);
    m_searchEdit->setFont(ThemeManager::uiFont(13));
    m_searchDebounce.setSingleShot(true);
    m_searchDebounce.setInterval(130);
    connect(m_searchEdit, &QLineEdit::textChanged, this, [this](const QString& text) {
        m_searchText = text.trimmed();
        m_searchDebounce.start();
    });
    connect(&m_searchDebounce, &QTimer::timeout, this, [this]() { applyFilter(); });
    root->addWidget(m_searchEdit);

    // ---------------- Splitter: books / clippings ----------------
    auto* splitter = new QSplitter(Qt::Horizontal, this);
    splitter->setChildrenCollapsible(false);
    splitter->setHandleWidth(10);

    m_bookList = new QListWidget(splitter);
    m_bookList->setMinimumWidth(220);
    m_bookList->setFont(ThemeManager::uiFont(12));
    m_bookList->setWordWrap(true);
    connect(m_bookList, &QListWidget::currentRowChanged, this, [this](int row) {
        showBook(row >= 0 && row < m_visibleGroups.size() ? row : -1);
    });
    splitter->addWidget(m_bookList);

    m_clippingsScroll = new QScrollArea(splitter);
    m_clippingsScroll->setWidgetResizable(true);
    m_clippingsHost = new QWidget(m_clippingsScroll);
    m_clippingsHost->setBackgroundRole(QPalette::NoRole);
    m_clippingsLy = new QVBoxLayout(m_clippingsHost);
    m_clippingsLy->setContentsMargins(4, 4, 8, 8);
    m_clippingsLy->setSpacing(10);
    m_clippingsScroll->setWidget(m_clippingsHost);
    splitter->addWidget(m_clippingsScroll);
    splitter->setStretchFactor(0, 0);
    splitter->setStretchFactor(1, 1);
    splitter->setSizes({280, 640});
    root->addWidget(splitter, 1);

    m_emptyHint = new QLabel(QStringLiteral("尚未载入书摘。点击「从 KPW6 读取」或「打开本地文件」开始。"), this);
    m_emptyHint->setFont(ThemeManager::uiFont(13));
    m_emptyHint->setProperty("tone", QStringLiteral("muted"));
    m_emptyHint->setWordWrap(true);
    m_clippingsLy->addWidget(m_emptyHint);
    m_clippingsLy->addStretch(1);

    // Recolouring is fully owned by ThemeManager's cached global QSS and the
    // widgets' own paletteUpdated handlers — no local setStyleSheet() here.
    connect(&ThemeManager::instance(), &ThemeManager::paletteUpdated, this, [this]() {
        if (isVisible()) {
            m_bookList->viewport()->update();
            m_clippingsScroll->viewport()->update();
        }
    });
}

void ClippingsView::updateStatsLabel() {
    m_statsLabel->setText(QStringLiteral("%1 本书 | %2 条书摘")
                              .arg(m_groups.size())
                              .arg(m_clippings.size()));
}

void ClippingsView::setClippings(const QVector<KindleClipping>& items) {
    m_clippings = items;
    m_groups = KindleClippingsParser::groupByBook(m_clippings);
    updateStatsLabel();
    applyFilter();
}

bool ClippingsView::loadFromFile(const QString& filePath, QString* errorOut) {
    const auto parsed = KindleClippingsParser::parseFile(filePath, errorOut);
    if (parsed.isEmpty()) {
        if (errorOut && errorOut->isEmpty()) {
            *errorOut = QStringLiteral("未解析到任何书摘：%1").arg(filePath);
        }
        return false;
    }
    setClippings(parsed);
    return true;
}

void ClippingsView::applyFilter() {
    m_visibleGroups.clear();
    const QString needle = m_searchText;
    for (const auto& g : m_groups) {
        if (!needle.isEmpty()) {
            bool matched = g.bookTitle.contains(needle, Qt::CaseInsensitive) ||
                           g.author.contains(needle, Qt::CaseInsensitive);
            if (!matched) {
                for (const auto& clip : g.items) {
                    if (clip.content.contains(needle, Qt::CaseInsensitive)) {
                        matched = true;
                        break;
                    }
                }
            }
            if (!matched) continue;
        }
        m_visibleGroups.append(g);
    }
    rebuildBookList();
}

void ClippingsView::rebuildBookList() {
    m_bookList->blockSignals(true);
    m_bookList->clear();
    for (int i = 0; i < m_visibleGroups.size(); ++i) {
        const auto& g = m_visibleGroups.at(i);
        QString line2;
        if (!g.author.isEmpty()) line2 += g.author;
        if (!line2.isEmpty()) line2 += QStringLiteral(" | ");
        line2 += QStringLiteral("%1 条").arg(g.items.size());
        auto* item = new QListWidgetItem(m_bookList);
        item->setText(QStringLiteral("%1\n%2").arg(g.bookTitle, line2));
        item->setData(Qt::UserRole, i);
    }
    m_bookList->blockSignals(false);
    if (m_bookList->count() > 0) {
        m_bookList->setCurrentRow(0);
    } else {
        showBook(-1);
    }
}

void ClippingsView::showBook(int groupIndex) {
    m_currentGroup = groupIndex;

    // Clear existing cards (keep the trailing stretch alive by rebuilding).
    while (m_clippingsLy->count() > 0) {
        QLayoutItem* child = m_clippingsLy->takeAt(0);
        if (child->widget()) child->widget()->deleteLater();
        delete child;
    }

    if (groupIndex < 0 || groupIndex >= m_visibleGroups.size()) {
        m_emptyHint = new QLabel(
            m_clippings.isEmpty() && m_searchText.isEmpty()
                ? QStringLiteral("尚未载入书摘。点击「从 KPW6 读取」或「打开本地文件」开始。")
                : QStringLiteral("没有匹配的书摘。"),
            m_clippingsHost);
        m_emptyHint->setFont(ThemeManager::uiFont(13));
        m_emptyHint->setProperty("tone", QStringLiteral("muted"));
        m_emptyHint->setWordWrap(true);
        m_clippingsLy->addWidget(m_emptyHint);
        m_clippingsLy->addStretch(1);
        return;
    }

    const auto& g = m_visibleGroups.at(groupIndex);
    auto* bookHead = new QLabel(
        g.author.isEmpty() ? g.bookTitle
                           : QStringLiteral("%1 | %2").arg(g.bookTitle, g.author),
        m_clippingsHost);
    bookHead->setFont(ThemeManager::displayFont(17, QFont::DemiBold));
    bookHead->setWordWrap(true);
    m_clippingsLy->addWidget(bookHead);

    for (const auto& clip : g.items) {
        m_clippingsLy->addWidget(makeClippingCard(clip, m_clippingsHost));
    }
    m_clippingsLy->addStretch(1);
}

void ClippingsView::readFromDeviceAsync() {
    if (m_deviceBusy) return;
    m_deviceBusy = true;
    emit toastRequested(QStringLiteral("正在从 KPW6 读取书摘…"));

    QPointer<ClippingsView> self(this);
    (void)QtConcurrent::run([self]() {
        // 1) Prefer a USB mass-storage style mounted drive copy.
        QString path;
        QString err;
        bool viaWpd = false;
        QTemporaryDir download;
        const QStringList mounted = KindleClippingsParser::findMountedClippingsFiles();
        if (!mounted.isEmpty()) {
            path = mounted.first();
        } else if (download.isValid()) {
            // 2) Fall back to the WPD/MTP transport (MTP-only connection).
            WpdTransport transport;
            const QString tmpPath = download.filePath(QStringLiteral("My Clippings.txt"));
            if (transport.downloadDocument(QStringLiteral("My Clippings.txt"), tmpPath, &err)) {
                path = tmpPath;
                viaWpd = true;
            }
        } else {
            err = QStringLiteral("无法创建书摘临时目录，请检查磁盘空间");
        }

        QString parseErr;
        QVector<KindleClipping> clips;
        if (!path.isEmpty()) {
            clips = KindleClippingsParser::parseFile(path, &parseErr);
        }

        if (auto* app = QCoreApplication::instance()) {
            QMetaObject::invokeMethod(app, [self, clips, err, parseErr, viaWpd]() {
                if (!self) return;
                self->m_deviceBusy = false;
                if (clips.isEmpty()) {
                    const QString why = !err.isEmpty()
                        ? err
                        : (!parseErr.isEmpty() ? parseErr
                                               : QStringLiteral("未找到 KPW6 上的 My Clippings.txt"));
                    emit self->toastRequested(why, true);
                    return;
                }
                self->setClippings(clips);
                emit self->toastRequested(
                    QStringLiteral("已从%1载入 %2 条书摘")
                        .arg(viaWpd ? QStringLiteral("WPD 传输")
                                    : QStringLiteral("挂载盘符"))
                        .arg(clips.size()));
            }, Qt::QueuedConnection);
        }
    });
}

void ClippingsView::exportMarkdownAsync(bool currentBookOnly) {
    if (m_groups.isEmpty()) {
        emit toastRequested(QStringLiteral("暂无书摘可导出"), true);
        return;
    }
    QString onlyBook;
    if (currentBookOnly) {
        if (m_currentGroup < 0 || m_currentGroup >= m_visibleGroups.size()) {
            emit toastRequested(QStringLiteral("请先在左侧选择一本书"), true);
            return;
        }
        onlyBook = m_visibleGroups.at(m_currentGroup).bookTitle;
    }

    const QString suggested = onlyBook.isEmpty()
        ? QStringLiteral("Kindle书摘整理.md")
        : QStringLiteral("%1-书摘.md").arg(onlyBook.left(40));
    const QString path = QFileDialog::getSaveFileName(
        this, currentBookOnly ? QStringLiteral("导出当前书 Markdown")
                              : QStringLiteral("导出全部 Markdown"),
        suggested, QStringLiteral("Markdown (*.md);;所有文件 (*)"));
    if (path.isEmpty()) return;

    const QString md = KindleClippingsParser::exportMarkdown(m_groups, onlyBook);
    QFile out(path);
    if (!out.open(QIODevice::WriteOnly | QIODevice::Text)) {
        emit toastRequested(QStringLiteral("无法写入文件：%1").arg(path), true);
        return;
    }
    QTextStream ts(&out);
    ts.setEncoding(QStringConverter::Utf8);
    ts << md;
    out.close();
    emit toastRequested(currentBookOnly
        ? QStringLiteral("已导出当前书 Markdown：%1").arg(QFileInfo(path).fileName())
        : QStringLiteral("已导出全部 Markdown：%1").arg(QFileInfo(path).fileName()));
}

} // namespace inkdesk
