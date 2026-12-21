#pragma once

#include "core/library/BookModels.h"
#include "theme/GlowWidgets.h"

#include <QCheckBox>
#include <QComboBox>
#include <QDoubleSpinBox>
#include <QLabel>
#include <QLineEdit>
#include <QScrollArea>
#include <QWidget>

namespace inkdesk {

// Slide-in detail drawer. The body lives inside a frameless, transparent
// QScrollArea so 1024x660 windows never clip form fields or action buttons.
class BookDetailDrawer : public QWidget {
    Q_OBJECT
public:
    explicit BookDetailDrawer(QWidget* parent = nullptr);

    void setBook(const BookRecord& book);
    void clearBook();
    // Toggles the save button into/out of "saving in progress" state:
    // disabled with 「保存中…」 while the Calibre write is queued.
    void setSaving(bool saving);
    qint64 currentBookId() const { return m_book.calibreId; }

    // Width animation support (driven by MainWindow for open/close).
    void setAnimatedWidth(int width);

signals:
    void closeRequested();
    void saveMetadataRequested(qint64 calibreId,
                               const QString& title,
                               const QString& authors,
                               const QString& series,
                               double seriesIndex,
                               const QStringList& tags);
    void sendToKindleRequested(const BookRecord& book, bool verticalOverride);

protected:
    void paintEvent(QPaintEvent* event) override;

private:
    void refreshActionButtons();

    BookRecord m_book;
    bool m_saving = false;
    QScrollArea* m_scroll = nullptr;
    QWidget* m_body = nullptr;
    QLabel* m_coverLabel = nullptr;
    QLabel* m_metaSummary = nullptr;
    QLineEdit* m_titleEdit = nullptr;
    QLineEdit* m_authorEdit = nullptr;
    QLineEdit* m_seriesEdit = nullptr;
    QDoubleSpinBox* m_indexSpin = nullptr;
    QComboBox* m_tagCombo = nullptr;
    QCheckBox* m_verticalCheck = nullptr;
    GlowButton* m_closeBtn = nullptr;
    GlowButton* m_saveBtn = nullptr;
    GlowButton* m_sendBtn = nullptr;
};

} // namespace inkdesk
