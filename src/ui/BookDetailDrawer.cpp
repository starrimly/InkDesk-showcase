#include "ui/BookDetailDrawer.h"
#include "theme/MdIcons.h"
#include "theme/ThemeManager.h"

#include <QFileInfo>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QPainter>
#include <QPixmap>
#include <QScrollArea>
#include <QScrollBar>
#include <QVBoxLayout>
#include <algorithm>

namespace inkdesk {

BookDetailDrawer::BookDetailDrawer(QWidget* parent) : QWidget(parent) {
    setFixedWidth(340);
    setMinimumWidth(0);
    connect(&ThemeManager::instance(), &ThemeManager::paletteUpdated, this, [this]() {
        if (isVisible()) update();
    });

    auto* root = new QVBoxLayout(this);
    root->setContentsMargins(0, 0, 0, 0);
    root->setSpacing(0);

    // ---- Fixed header (always reachable, never scrolled away) -------------
    auto* headerHost = new QWidget(this);
    auto* hdr = new QHBoxLayout(headerHost);
    hdr->setContentsMargins(20, 18, 20, 10);
    hdr->setSpacing(8);

    auto* heading = new QLabel(QStringLiteral("书籍详情与微调"), headerHost);
    heading->setFont(ThemeManager::displayFont(16, QFont::DemiBold));
    m_closeBtn = new GlowButton(QStringLiteral("收起"), GlowButton::Variant::Ghost, headerHost);
    m_closeBtn->setIconId(icons::IconId::Close);
    m_closeBtn->setIconSize(14);
    m_closeBtn->setFixedSize(70, 28);
    connect(m_closeBtn, &QAbstractButton::clicked, this, &BookDetailDrawer::closeRequested);

    hdr->addWidget(heading, 1);
    hdr->addWidget(m_closeBtn);
    root->addWidget(headerHost);

    // ---- Scrollable body --------------------------------------------------
    m_scroll = new QScrollArea(this);
    m_scroll->setWidgetResizable(true);
    m_scroll->setFrameShape(QFrame::NoFrame);
    m_scroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    m_scroll->viewport()->setAutoFillBackground(false);
    m_scroll->setStyleSheet(QStringLiteral("QScrollArea { background: transparent; border: none; }"));

    m_body = new QWidget(m_scroll);
    m_body->setAttribute(Qt::WA_TranslucentBackground, false);
    auto* bodyLy = new QVBoxLayout(m_body);
    bodyLy->setContentsMargins(20, 6, 20, 20);
    bodyLy->setSpacing(14);

    // Cover preview
    m_coverLabel = new QLabel(m_body);
    m_coverLabel->setFixedSize(136, 186);
    m_coverLabel->setAlignment(Qt::AlignCenter);
    m_coverLabel->setStyleSheet(QStringLiteral("border-radius: 8px;"));

    m_metaSummary = new QLabel(m_body);
    m_metaSummary->setWordWrap(true);
    m_metaSummary->setFont(ThemeManager::monoFont(11));
    m_metaSummary->setAlignment(Qt::AlignTop | Qt::AlignLeft);

    auto* topRow = new QHBoxLayout();
    topRow->setSpacing(14);
    topRow->addWidget(m_coverLabel, 0, Qt::AlignTop);
    topRow->addWidget(m_metaSummary, 1);
    bodyLy->addLayout(topRow);

    // Editable fields
    auto* form = new QFormLayout();
    form->setSpacing(10);
    form->setLabelAlignment(Qt::AlignLeft);
    form->setFieldGrowthPolicy(QFormLayout::AllNonFixedFieldsGrow);
    form->setRowWrapPolicy(QFormLayout::DontWrapRows);

    m_titleEdit = new QLineEdit(m_body);
    m_authorEdit = new QLineEdit(m_body);
    m_seriesEdit = new QLineEdit(m_body);
    m_indexSpin = new QDoubleSpinBox(m_body);
    m_indexSpin->setRange(0.0, 9999.0);
    m_indexSpin->setDecimals(1);

    m_tagCombo = new QComboBox(m_body);
    m_tagCombo->addItems({QStringLiteral("文字書"), QStringLiteral("輕小說"),
                          QStringLiteral("漫畫"), QStringLiteral("學習資料")});

    m_verticalCheck = new QCheckBox(QStringLiteral("强制竖排注入 (vertical-rl)"), m_body);

    form->addRow(QStringLiteral("书名"), m_titleEdit);
    form->addRow(QStringLiteral("作者"), m_authorEdit);
    form->addRow(QStringLiteral("系列"), m_seriesEdit);
    form->addRow(QStringLiteral("卷号"), m_indexSpin);
    form->addRow(QStringLiteral("分类"), m_tagCombo);
    bodyLy->addLayout(form);
    bodyLy->addWidget(m_verticalCheck);

    bodyLy->addStretch();

    // Actions
    m_saveBtn = new GlowButton(QStringLiteral("保存修改"), GlowButton::Variant::Subtle, m_body);
    m_saveBtn->setIconId(icons::IconId::Check);
    m_saveBtn->setIconSize(15);
    m_sendBtn = new GlowButton(QStringLiteral("转换并发送至 KPW6"), GlowButton::Variant::Primary, m_body);
    m_sendBtn->setIconId(icons::IconId::Send);
    m_sendBtn->setIconSize(16);
    m_saveBtn->setFixedHeight(38);
    m_sendBtn->setFixedHeight(40);
    m_saveBtn->setMinimumWidth(180);
    m_sendBtn->setMinimumWidth(180);

    connect(m_saveBtn, &QAbstractButton::clicked, this, [this]() {
        if (m_book.calibreId < 0) return;
        emit saveMetadataRequested(
            m_book.calibreId,
            m_titleEdit->text().trimmed(),
            m_authorEdit->text().trimmed(),
            m_seriesEdit->text().trimmed(),
            m_indexSpin->value(),
            {m_tagCombo->currentText()});
    });

    connect(m_sendBtn, &QAbstractButton::clicked, this, [this]() {
        if (m_book.calibreId < 0) return;
        BookRecord copy = m_book;
        copy.title = m_titleEdit->text().trimmed().isEmpty() ? m_book.title : m_titleEdit->text().trimmed();
        copy.authors = m_authorEdit->text().trimmed();
        copy.series = m_seriesEdit->text().trimmed();
        copy.seriesIndex = m_indexSpin->value();
        copy.tags = {m_tagCombo->currentText()};
        copy.verticalLayout = m_verticalCheck->isChecked();
        emit sendToKindleRequested(copy, m_verticalCheck->isChecked());
    });

    bodyLy->addWidget(m_saveBtn);
    bodyLy->addWidget(m_sendBtn);

    m_scroll->setWidget(m_body);
    root->addWidget(m_scroll, 1);

    refreshActionButtons();
}

void BookDetailDrawer::setAnimatedWidth(int width) {
    const int w = std::max(0, width);
    setFixedWidth(w);
    setVisible(w > 0);
}

void BookDetailDrawer::refreshActionButtons() {
    const bool hasBook = m_book.calibreId >= 0;
    m_saveBtn->setEnabled(hasBook && !m_saving);
    m_sendBtn->setEnabled(hasBook);
}

void BookDetailDrawer::setSaving(bool saving) {
    if (m_saving == saving) return;
    m_saving = saving;
    m_saveBtn->setText(saving ? QStringLiteral("保存中…")
                               : QStringLiteral("保存修改"));
    refreshActionButtons();
}

void BookDetailDrawer::setBook(const BookRecord& book) {
    m_book = book;

    m_titleEdit->setText(book.title);
    m_authorEdit->setText(book.authors);
    m_seriesEdit->setText(book.series);
    m_indexSpin->setValue(book.seriesIndex);
    const int idx = m_tagCombo->findText(book.primaryCategoryTag());
    m_tagCombo->setCurrentIndex(idx >= 0 ? idx : 0);
    m_verticalCheck->setChecked(book.verticalLayout);

    // Keep the beginning of long titles/authors/series visible instead of the tail.
    m_titleEdit->setCursorPosition(0);
    m_titleEdit->setToolTip(book.title);
    m_authorEdit->setCursorPosition(0);
    m_authorEdit->setToolTip(book.authors);
    m_seriesEdit->setCursorPosition(0);
    m_seriesEdit->setToolTip(book.series);

    QPixmap pm;
    if (!book.coverPath.isEmpty() && QFileInfo::exists(book.coverPath)) {
        pm.load(book.coverPath);
    }
    if (!pm.isNull()) {
        // HiDPI-crisp cover: render at devicePixelRatioF and tag the pixmap so
        // Qt draws it at logical size with full physical resolution.
        const qreal dpr = std::max(1.0, devicePixelRatioF());
        const QSize logical = m_coverLabel->size();
        QPixmap scaled = pm.scaled(logical * dpr, Qt::KeepAspectRatio, Qt::SmoothTransformation);
        scaled.setDevicePixelRatio(dpr);
        m_coverLabel->setText({});
        m_coverLabel->setPixmap(scaled);
    } else {
        m_coverLabel->setPixmap({});
        m_coverLabel->setText(QStringLiteral("无封面"));
    }

    QStringList fmts;
    for (const auto& f : book.formats) fmts.append(f.format);
    const double mb = book.totalSizeBytes() / 1048576.0;
    m_metaSummary->setText(
        QStringLiteral("ID #%1\n\n格式：%2\n体积：%3 MB\n状态：%4")
            .arg(book.calibreId)
            .arg(fmts.join(QStringLiteral(" / ")))
            .arg(mb, 0, 'f', 2)
            .arg(book.onDevice ? QStringLiteral("已在 KPW6") : QStringLiteral("本地库")));

    refreshActionButtons();
    if (m_scroll && m_scroll->verticalScrollBar()) {
        m_scroll->verticalScrollBar()->setValue(0);
    }
}

void BookDetailDrawer::clearBook() {
    m_book = {};
    m_titleEdit->clear();
    m_authorEdit->clear();
    m_seriesEdit->clear();
    m_indexSpin->setValue(0.0);
    m_tagCombo->setCurrentIndex(0);
    m_verticalCheck->setChecked(false);
    m_coverLabel->setPixmap({});
    m_coverLabel->setText({});
    m_metaSummary->clear();
    refreshActionButtons();
}

void BookDetailDrawer::paintEvent(QPaintEvent*) {
    const auto& p = ThemeManager::instance().palette();
    QPainter painter(this);
    painter.fillRect(rect(), p.bgSurface);
    painter.setPen(QPen(p.hairlineStrong, 1.0));
    painter.drawLine(0, 0, 0, height());
}

} // namespace inkdesk
