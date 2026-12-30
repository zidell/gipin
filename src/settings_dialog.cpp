#include "settings_dialog.hpp"

#include "autostart.hpp"
#include "gipin_core.hpp"
#include "hotkey.hpp"

#include <QCheckBox>
#include <QDialogButtonBox>
#include <QDir>
#include <QDoubleSpinBox>
#include <QFile>
#include <QFileDialog>
#include <QFileInfo>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QKeySequenceEdit>
#include <QLabel>
#include <QLineEdit>
#include <QMessageBox>
#include <QPushButton>

namespace gipin {

namespace {

QString savedMarker(const QString &configPath) {
    return QFileInfo(configPath).absolutePath() + QStringLiteral("/.settings-saved");
}

}  // namespace

SettingsDialog::SettingsDialog(const QString &configPath, QWidget *parent)
    : QDialog(parent), configPath_(configPath), loaded_(loadConfigFile(configPath).config) {
    setWindowTitle(QStringLiteral("Gipin 설정"));
    setMinimumWidth(460);
    auto *form = new QFormLayout(this);

    hotkey_ = new QKeySequenceEdit(this);
    hotkey_->setMaximumSequenceLength(1);
    hotkey_->setClearButtonEnabled(true);
    if (const auto current = parseHotkey(effectiveHotkey(loaded_))) {
        hotkey_->setKeySequence(sequenceFromHotkey(*current));
    }
    form->addRow(QStringLiteral("캡처 단축키"), hotkey_);
    hotkeyStatus_ = new QLabel(this);
    hotkeyStatus_->setWordWrap(true);
    hotkeyStatus_->hide();
    form->addRow(QString(), hotkeyStatus_);

    autoSave_ = new QCheckBox(QStringLiteral("캡처를 폴더에 자동 저장"), this);
    autoSave_->setChecked(loaded_.autoSave);
    form->addRow(QString(), autoSave_);

    auto *folderRow = new QHBoxLayout;
    folder_ = new QLineEdit(loaded_.screenshotsDir, this);
    folder_->setPlaceholderText(QDir::toNativeSeparators(osDefaultScreenshotsDir()));
    auto *browse = new QPushButton(QStringLiteral("찾아보기…"), this);
    browse->setAutoDefault(false);
    folderRow->addWidget(folder_);
    folderRow->addWidget(browse);
    form->addRow(QStringLiteral("저장 폴더"), folderRow);
    connect(browse, &QPushButton::clicked, this, [this]() {
        const QString start = folder_->text().isEmpty() ? folder_->placeholderText() : folder_->text();
        const QString chosen = QFileDialog::getExistingDirectory(this, QStringLiteral("저장 폴더"), start);
        if (!chosen.isEmpty()) {
            folder_->setText(QDir::toNativeSeparators(chosen));
        }
    });
    const auto syncFolder = [this, browse](bool on) {
        folder_->setEnabled(on);
        browse->setEnabled(on);
    };
    connect(autoSave_, &QCheckBox::toggled, this, syncFolder);
    syncFolder(loaded_.autoSave);

    autoCopy_ = new QCheckBox(QStringLiteral("캡처를 클립보드에 자동 복사"), this);
    autoCopy_->setChecked(loaded_.autoCopy);
    form->addRow(QString(), autoCopy_);

    fade_ = new QDoubleSpinBox(this);
    fade_->setRange(0.0, kMaxFadeAfterSeconds);
    fade_->setDecimals(1);
    fade_->setSingleStep(0.5);
    fade_->setSuffix(QStringLiteral("초 후"));
    fade_->setSpecialValueText(QStringLiteral("사라지지 않음"));
    fade_->setValue(loaded_.fadeAfterSeconds);
    form->addRow(QStringLiteral("핀이 사라지는 시간"), fade_);

    opacity_ = new QDoubleSpinBox(this);
    opacity_->setRange(kMinOpacity * 100, kMaxOpacity * 100);
    opacity_->setDecimals(0);
    opacity_->setSuffix(QStringLiteral("%"));
    opacity_->setValue(loaded_.opacity * 100);
    form->addRow(QStringLiteral("핀 초기 불투명도"), opacity_);

    autostartWas_ = autostartEnabled();
    autostart_ = new QCheckBox(QStringLiteral("로그인할 때 자동 실행"), this);
    // 처음 설정할 때는 켜 둔다. 그래야 재부팅 뒤에도 단축키가 동작한다.
    autostart_->setChecked(autostartWas_ || !QFileInfo::exists(savedMarker(configPath_)));
    form->addRow(QString(), autostart_);

    auto *buttons = new QDialogButtonBox(QDialogButtonBox::Save | QDialogButtonBox::Cancel, this);
    connect(buttons, &QDialogButtonBox::accepted, this, &SettingsDialog::accept);
    connect(buttons, &QDialogButtonBox::rejected, this, &SettingsDialog::reject);
    form->addRow(buttons);
}

void SettingsDialog::setHotkeyStatus(const QString &error) {
    hotkeyStatus_->setText(error);
    hotkeyStatus_->setVisible(!error.isEmpty());
}

void SettingsDialog::accept() {
    QList<ConfigUpdate> updates;

    const QKeySequence sequence = hotkey_->keySequence();
    QString hotkeyText = QStringLiteral("none");
    if (!sequence.isEmpty()) {
        const auto hotkey = hotkeyFromSequence(sequence);
        if (!hotkey) {
            QMessageBox::warning(this, windowTitle(),
                                 QStringLiteral("단축키는 수식키와 A-Z, 0-9, F1-F12 중 하나를 함께 눌러야 합니다."));
            return;
        }
        hotkeyText = formatHotkey(*hotkey);
    }
    const auto before = parseHotkey(effectiveHotkey(loaded_));
    if (hotkeyText != (before ? formatHotkey(*before) : QStringLiteral("none"))) {
        updates.append({QStringLiteral("hotkey"), tomlQuote(hotkeyText)});
    }
    if (autoSave_->isChecked() != loaded_.autoSave) {
        updates.append({QStringLiteral("auto_save"), autoSave_->isChecked() ? QStringLiteral("true") : QStringLiteral("false")});
    }
    if (folder_->text().trimmed() != loaded_.screenshotsDir) {
        updates.append({QStringLiteral("screenshots_dir"), tomlQuote(folder_->text().trimmed())});
    }
    if (autoCopy_->isChecked() != loaded_.autoCopy) {
        updates.append({QStringLiteral("auto_copy"), autoCopy_->isChecked() ? QStringLiteral("true") : QStringLiteral("false")});
    }
    if (qAbs(fade_->value() - loaded_.fadeAfterSeconds) > 0.05) {
        updates.append({QStringLiteral("fade_after_seconds"), QString::number(fade_->value(), 'f', 1)});
    }
    if (qAbs(opacity_->value() - loaded_.opacity * 100) > 0.5) {
        updates.append({QStringLiteral("opacity"), QString::number(opacity_->value() / 100.0, 'f', 2)});
    }

    QString error;
    if (!updates.isEmpty() && !saveConfigValues(configPath_, updates, &error)) {
        QMessageBox::warning(this, windowTitle(), QStringLiteral("설정을 저장하지 못했습니다: %1").arg(error));
        return;
    }
    if (autostart_->isChecked() != autostartWas_ && !setAutostartEnabled(autostart_->isChecked(), &error)) {
        QMessageBox::warning(this, windowTitle(), QStringLiteral("자동 실행 설정에 실패했습니다: %1").arg(error));
        return;
    }
    QFile marker(savedMarker(configPath_));
    if (!marker.open(QIODevice::WriteOnly)) {
        qWarning("gipin: 설정 저장 표시를 만들지 못했습니다");
    }
    QDialog::accept();
}

}  // namespace gipin
