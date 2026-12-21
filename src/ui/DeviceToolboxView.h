#pragma once

#include "core/AppConfig.h"
#include "core/device/IKindleTransport.h"
#include "theme/GlowWidgets.h"

#include <QCheckBox>
#include <QComboBox>
#include <QLabel>
#include <QLineEdit>
#include <QTableWidget>
#include <QTimer>
#include <QWidget>

namespace inkdesk {

class DeviceToolboxView : public QWidget {
    Q_OBJECT
public:
    explicit DeviceToolboxView(QWidget* parent = nullptr);

    void setDeviceState(const DeviceInfo& info, const QVector<DeviceFile>& docs);
    void loadConfig(const AppConfig& cfg);

signals:
    void refreshDeviceRequested();
    void deleteDeviceFilesRequested(const QStringList& namesOrIds);
    void deployFontsRequested(const QStringList& fontFilePaths);
    void exportCollectionGuideRequested();
    void configSaved(const AppConfig& newConfig);
    void toastRequested(const QString& text, bool isError);

private:
    void populateFontsSummary(const QString& fontsDir);
    void rebuildDocTable();

    DeviceInfo m_device;
    QVector<DeviceFile> m_docs;
    AppConfig m_config;

    QLabel* m_devTitle = nullptr;
    QLabel* m_devSpaceText = nullptr;
    LuminousProgressBar* m_spaceBar = nullptr;
    QLineEdit* m_docSearch = nullptr;
    QTableWidget* m_docTable = nullptr;
    GlowButton* m_deleteButton = nullptr;
    // Single-shot 150ms debounce: rebuilding the table on every keystroke is
    // what made long documents/ lists stutter.
    QTimer m_searchDebounce;

    QLabel* m_fontInfoLabel = nullptr;
    QStringList m_availableFonts;

    QLineEdit* m_calibreLibEdit = nullptr;
    QLineEdit* m_calibreBinEdit = nullptr;
    QLineEdit* m_mangaDirsEdit = nullptr;
    QLineEdit* m_kindlegenEdit = nullptr;
    QLineEdit* m_cacheDirEdit = nullptr;
    QComboBox* m_pdfModeCombo = nullptr;
    QComboBox* m_cachePolicyCombo = nullptr;
    QCheckBox* m_glowCheck = nullptr;
    QLabel* m_healthLabel = nullptr;
};

} // namespace inkdesk
