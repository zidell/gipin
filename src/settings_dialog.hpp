#pragma once

#include "gipin_config.hpp"

#include <QDialog>

class QCheckBox;
class QDoubleSpinBox;
class QKeySequenceEdit;
class QLabel;
class QLineEdit;

namespace gipin {

// config.toml을 읽고, 바뀐 항목만 주석을 유지한 채 다시 쓴다.
class SettingsDialog : public QDialog {
    Q_OBJECT
public:
    explicit SettingsDialog(const QString &configPath, QWidget *parent = nullptr);

    void setHotkeyStatus(const QString &error);
    void accept() override;

private:
    QString configPath_;
    Config loaded_;
    bool autostartWas_ = false;
    QKeySequenceEdit *hotkey_ = nullptr;
    QLabel *hotkeyStatus_ = nullptr;
    QCheckBox *autoSave_ = nullptr;
    QLineEdit *folder_ = nullptr;
    QCheckBox *autoCopy_ = nullptr;
    QDoubleSpinBox *fade_ = nullptr;
    QDoubleSpinBox *opacity_ = nullptr;
    QCheckBox *autostart_ = nullptr;
};

}  // namespace gipin
