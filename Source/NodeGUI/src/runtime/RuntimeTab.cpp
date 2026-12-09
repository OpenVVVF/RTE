#include "RuntimeTab.h"

#include "ConsolePanel.h"
#include "FramKeysManager.h"
#include "RuntimeController.h"
#include "RuntimeSessionExporter.h"
#include "SignalTablePanel.h"
#include "TelemetryPanel.h"

#include <QComboBox>
#include <QDateTime>
#include <QDialog>
#include <QDir>
#include <QFileDialog>
#include <QFileInfo>
#include <QFontMetrics>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QMessageBox>
#include <QMetaObject>
#include <QPushButton>
#include <QPlainTextEdit>
#include <QSettings>
#include <QSignalBlocker>
#include <QSizePolicy>
#include <QVBoxLayout>

#include <nlohmann/json.hpp>

#include <algorithm>

namespace NodeGUI::runtime {

namespace {

constexpr int kMaxRecentPresets = 10;

QSettings MakeSettings() {
    return QSettings(QStringLiteral("RTE"), QStringLiteral("RTEStudio"));
}

bool LayoutIsEmpty(const std::array<QStringList, 3>& sets) {
    for (const QStringList& list : sets) {
        if (!list.isEmpty()) {
            return false;
        }
    }
    return true;
}

bool LayoutHasC2000Signals(const std::array<QStringList, 3>& sets) {
    for (const auto& list : sets)
        for (const auto& key : list)
            if (key.startsWith(QStringLiteral("c2000_"))) return true;
    return false;
}

}  // namespace

RuntimeTab::~RuntimeTab() {
    WaitForExport();
}

void RuntimeTab::WaitForExport() {
    if (exportThread_.joinable()) exportThread_.join();
}

std::array<QStringList, 3> RuntimeTab::BuiltinSpwmLayout() {
    return {{
        QStringList{QStringLiteral("pwm_gate_u"),
                    QStringLiteral("pwm_gate_v"),
                    QStringLiteral("pwm_gate_w")},
        QStringList{QStringLiteral("duty_u"),
                    QStringLiteral("duty_v"),
                    QStringLiteral("duty_w")},
        QStringList{QStringLiteral("i_a"), QStringLiteral("i_b"), QStringLiteral("i_c")},
    }};
}

std::array<QStringList, 3> RuntimeTab::BuiltinFocLayout() {
    return {{
        QStringList{QStringLiteral("cg_id_a"), QStringLiteral("cg_iq_a")},
        QStringList{QStringLiteral("cg_vd_v"), QStringLiteral("cg_vq_v")},
        QStringList{QStringLiteral("cg_iu_a"),
                    QStringLiteral("cg_iv_a"),
                    QStringLiteral("cg_iw_a")},
    }};
}

std::array<QStringList, 3> RuntimeTab::BuiltinNativeFocLayout() {
    return {{
        QStringList{QStringLiteral("foc_id_cmd"), QStringLiteral("foc_id"),
                    QStringLiteral("foc_iq_cmd"), QStringLiteral("foc_iq")},
        QStringList{QStringLiteral("foc_vd"), QStringLiteral("foc_vq"),
                    QStringLiteral("foc_vdc")},
        QStringList{QStringLiteral("foc_iu"), QStringLiteral("foc_iv"),
                    QStringLiteral("foc_iw")},
    }};
}

std::array<QStringList, 3> RuntimeTab::BuiltinC2000Layout() {
    return {{
        QStringList{QStringLiteral("c2000_adc_a0")},
        QStringList{QStringLiteral("c2000_adc_a0_raw")},
        QStringList{QStringLiteral("control_outputs_enabled")},
    }};
}

void RuntimeTab::EnsureBuiltinPresets() {
    auto settings = MakeSettings();
    const bool hasSpwm = settings.contains(QStringLiteral("runtime/presets/SPWM"));
    const bool hasFoc = settings.contains(QStringLiteral("runtime/presets/FOC"));
    if (hasSpwm && hasFoc) {
        return;
    }

    if (!hasSpwm) {
        const auto layout = BuiltinSpwmLayout();
        settings.beginGroup(QStringLiteral("runtime/presets/SPWM"));
        for (int i = 0; i < 3; ++i) {
            settings.setValue(QStringLiteral("graph%1").arg(i + 1), layout[i]);
        }
        settings.endGroup();
    }

    if (!hasFoc) {
        const auto layout = BuiltinFocLayout();
        settings.beginGroup(QStringLiteral("runtime/presets/FOC"));
        for (int i = 0; i < 3; ++i) {
            settings.setValue(QStringLiteral("graph%1").arg(i + 1), layout[i]);
        }
        settings.endGroup();
    }

    QStringList recent = settings.value(QStringLiteral("runtime/recent")).toStringList();
    if (!hasSpwm && !recent.contains(QStringLiteral("SPWM"))) {
        recent.prepend(QStringLiteral("SPWM"));
    }
    if (!hasFoc && !recent.contains(QStringLiteral("FOC"))) {
        recent.prepend(QStringLiteral("FOC"));
    }
    while (recent.size() > kMaxRecentPresets) {
        recent.removeLast();
    }
    settings.setValue(QStringLiteral("runtime/recent"), recent);
}

void RuntimeTab::ApplyLayoutIfEmpty(const std::array<QStringList, 3>& layout,
                                    bool force) {
    if (!force && !LayoutIsEmpty(signalTablePanel_->GraphSignalSets())) {
        return;
    }
    signalTablePanel_->SetGraphSignalSets(layout);
    if (layout == BuiltinFocLayout() || layout == BuiltinNativeFocLayout()) {
        ApplyFocViewWindows();
        presetStatus_->setText(QStringLiteral("applied FOC plot layout"));
    } else if (layout == BuiltinC2000Layout()) {
        const QSignalBlocker blockSignals(signalTablePanel_);
        signalTablePanel_->SetViewSeconds(1.0);
        telemetryPanel_->SetGraphViewSeconds({1.0, 1.0, 1.0});
        presetStatus_->setText(QStringLiteral("applied C2000 plot layout"));
    } else {
        ApplySpwmViewWindows();
        presetStatus_->setText(QStringLiteral("applied SPWM plot layout"));
    }
}

void RuntimeTab::ApplySpwmViewWindows() {
    // G1 scope (~5 carrier periods @ 100 Hz), G2 duty slow, G3 current.
    // The slider path only syncs the shared-window control; its
    // viewSecondsChanged emission must not fire here, or it would stomp the
    // per-plot windows with one uniform window.
    const QSignalBlocker blockSignals(signalTablePanel_);
    signalTablePanel_->SetViewSeconds(1.0);
    telemetryPanel_->SetGraphViewSeconds({0.05, 1.0, 0.5});
}

void RuntimeTab::ApplyFocViewWindows() {
    // G1 d/q current, G2 d/q voltage, G3 phase currents.
    const QSignalBlocker blockSignals(signalTablePanel_);
    signalTablePanel_->SetViewSeconds(0.5);
    telemetryPanel_->SetGraphViewSeconds({0.5, 0.5, 0.5});
}

void RuntimeTab::UpdateDeviceScope() {
    if (!device_scope_enabled_) return;
    QStringList selected;
    const auto& available = controller_->Store().SignalNames();
    for (const auto& set : signalTablePanel_->GraphSignalSets()) {
        for (const auto& key : set)
            if (std::find(available.begin(), available.end(), key.toStdString()) != available.end()
                && !selected.contains(key))
                selected.push_back(key);
    }
    if (selected.isEmpty()) return;
    controller_->SendCommandRaw("scope none", "ui");
    for (const auto& key : selected)
        controller_->SendCommandRaw("scope add " + key.toStdString(), "ui");
}

RuntimeTab::RuntimeTab(RuntimeController* controller, QWidget* parent)
    : QWidget(parent)
    , controller_(controller) {
    framKeysManager_ = new FramKeysManager(controller_, this);

    auto* layout = new QVBoxLayout(this);

    // Link status header (same fields as the old app's header line), plus a
    // full-session export that is independent of the rolling plot buffers.
    auto* headerRow = new QHBoxLayout;
    headerLabel_ = new QLabel(this);
    // The port path and counters change while telemetry streams. They must not
    // become the central widget's minimum width and squeeze the dock panels.
    headerLabel_->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
    headerLabel_->setMinimumWidth(0);
    headerRow->addWidget(headerLabel_, 1);
    exportStatus_ = new QLabel(this);
    exportStatus_->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
    exportStatus_->setMinimumWidth(0);
    headerRow->addWidget(exportStatus_);
    auto* clearSessionButton =
        new QPushButton(QStringLiteral("Clear Session"), this);
    clearSessionButton->setToolTip(
        QStringLiteral("Discard all telemetry, console output, and commands recorded in this session"));
    connect(clearSessionButton,
            &QPushButton::clicked,
            this,
            &RuntimeTab::OnClearSession);
    headerRow->addWidget(clearSessionButton);
    auto* exportButton =
        new QPushButton(QStringLiteral("Export Session\u2026"), this);
    exportButton->setToolTip(
        QStringLiteral("Save all telemetry, console output, and commands from this runtime session"));
    connect(exportButton,
            &QPushButton::clicked,
            this,
            &RuntimeTab::OnExportSession);
    headerRow->addWidget(exportButton);
    auto* inspectButton = new QPushButton(QStringLiteral("Inspect Firmware & Signals…"), this);
    inspectButton->setToolTip(QStringLiteral(
        "Show the running firmware's graph manifest, control state, fault flags, and signal freshness"));
    connect(inspectButton, &QPushButton::clicked, this, [this] {
        const auto view = controller_->Store().GetDeviceView();
        nlohmann::json report = {
            {"frame_age_s", view.stats.frameAgeSeconds < 0.0
                ? nlohmann::json(nullptr) : nlohmann::json(view.stats.frameAgeSeconds)},
            {"control_state", view.latestStr.count("control_state")
                ? nlohmann::json(view.latestStr.at("control_state")) : nlohmann::json(nullptr)},
            {"tim_isr_running", view.latest.count("tim_isr_running")
                ? nlohmann::json(view.latest.at("tim_isr_running")) : nlohmann::json(nullptr)},
            {"control_outputs_enabled", view.latest.count("control_outputs_enabled")
                ? nlohmann::json(view.latest.at("control_outputs_enabled")) : nlohmann::json(nullptr)},
            {"fault_flags_hex", view.latestStr.count("fault_flags_hex")
                ? nlohmann::json(view.latestStr.at("fault_flags_hex")) : nlohmann::json(nullptr)},
            {"fault_active_names", view.latestStr.count("fault_active_names")
                ? nlohmann::json(view.latestStr.at("fault_active_names")) : nlohmann::json(nullptr)},
            {"main_fault_flags_hex", view.latestStr.count("main_fault_flags_hex")
                ? nlohmann::json(view.latestStr.at("main_fault_flags_hex")) : nlohmann::json(nullptr)},
            {"main_fault_names", view.latestStr.count("main_fault_names")
                ? nlohmann::json(view.latestStr.at("main_fault_names")) : nlohmann::json(nullptr)},
            {"coprocessor_fault_flags_hex", view.latestStr.count("coprocessor_fault_flags_hex")
                ? nlohmann::json(view.latestStr.at("coprocessor_fault_flags_hex")) : nlohmann::json(nullptr)},
            {"coprocessor_fault_names", view.latestStr.count("coprocessor_fault_names")
                ? nlohmann::json(view.latestStr.at("coprocessor_fault_names")) : nlohmann::json(nullptr)},
            {"coprocessor_safety_state", view.latestStr.count("coprocessor_safety_state")
                ? nlohmann::json(view.latestStr.at("coprocessor_safety_state")) : nlohmann::json(nullptr)},
            {"coprocessor_clear_result", view.latestStr.count("coprocessor_clear_result")
                ? nlohmann::json(view.latestStr.at("coprocessor_clear_result")) : nlohmann::json(nullptr)},
            {"pwm_moe", view.latest.count("pwm_moe")
                ? nlohmann::json(view.latest.at("pwm_moe")) : nlohmann::json(nullptr)},
            {"signal_age_s", view.ageSeconds},
        };
        if (const auto it = view.latestStr.find("fw_manifest"); it != view.latestStr.end()) {
            const auto manifest = nlohmann::json::parse(it->second, nullptr, false);
            report["firmware_manifest"] = manifest.is_discarded()
                ? nlohmann::json("incomplete or invalid manifest") : manifest;
        } else {
            report["firmware_manifest"] = "not announced by this image";
        }
        QDialog dialog(this);
        dialog.setWindowTitle(QStringLiteral("Firmware and Signal Diagnostics"));
        dialog.resize(850, 650);
        auto* dialogLayout = new QVBoxLayout(&dialog);
        auto* text = new QPlainTextEdit(&dialog);
        text->setReadOnly(true);
        text->setPlainText(QString::fromStdString(report.dump(2)));
        dialogLayout->addWidget(text);
        auto* close = new QPushButton(QStringLiteral("Close"), &dialog);
        connect(close, &QPushButton::clicked, &dialog, &QDialog::accept);
        dialogLayout->addWidget(close);
        dialog.exec();
    });
    headerRow->addWidget(inspectButton);
    layout->addLayout(headerRow);

    // Graph-layout presets.
    auto* presetRow = new QHBoxLayout;
    presetNameEdit_ = new QLineEdit(this);
    presetNameEdit_->setPlaceholderText(QStringLiteral("Layout name"));
    presetNameEdit_->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
    presetRow->addWidget(presetNameEdit_, 1);
    auto* saveButton = new QPushButton(QStringLiteral("Save"), this);
    connect(saveButton, &QPushButton::clicked, this, &RuntimeTab::OnSavePreset);
    presetRow->addWidget(saveButton);
    recentCombo_ = new QComboBox(this);
    recentCombo_->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
    presetRow->addWidget(recentCombo_, 1);
    auto* loadButton = new QPushButton(QStringLiteral("Load"), this);
    connect(loadButton, &QPushButton::clicked, this, &RuntimeTab::OnLoadPreset);
    presetRow->addWidget(loadButton);
    auto* spwmButton = new QPushButton(QStringLiteral("SPWM"), this);
    spwmButton->setToolTip(QStringLiteral("Apply the SPWM demo plot layout"));
    connect(spwmButton, &QPushButton::clicked, this, &RuntimeTab::OnLoadBuiltinSpwm);
    presetRow->addWidget(spwmButton);
    auto* focButton = new QPushButton(QStringLiteral("FOC"), this);
    focButton->setToolTip(QStringLiteral("Apply the FOC plot layout"));
    connect(focButton, &QPushButton::clicked, this, &RuntimeTab::OnLoadBuiltinFoc);
    presetRow->addWidget(focButton);
    c2000StartButton_ = new QPushButton(QStringLiteral("Start C2000"), this);
    c2000StartButton_->setToolTip(QStringLiteral("Enable C2000 graph PWM outputs"));
    c2000StartButton_->hide();
    connect(c2000StartButton_, &QPushButton::clicked, this, [this] {
        controller_->SendCommand("control start");
    });
    presetRow->addWidget(c2000StartButton_);
    c2000StopButton_ = new QPushButton(QStringLiteral("Stop C2000"), this);
    c2000StopButton_->setToolTip(QStringLiteral("Disable C2000 graph PWM outputs"));
    c2000StopButton_->hide();
    connect(c2000StopButton_, &QPushButton::clicked, this, [this] {
        controller_->SendCommand("control stop");
    });
    presetRow->addWidget(c2000StopButton_);
    presetStatus_ = new QLabel(this);
    presetRow->addWidget(presetStatus_);
    presetRow->addStretch(1);
    layout->addLayout(presetRow);

    // The plots are the central content; the signal table and console are
    // dockable panels hosted by the main window (created here, fetched via
    // GetSignalTable()/GetConsole()).
    signalTablePanel_ = new SignalTablePanel(controller_);
    consolePanel_ = new ConsolePanel(controller_);

    telemetryPanel_ = new TelemetryPanel(controller_, this);
    layout->addWidget(telemetryPanel_, 1);

    connect(signalTablePanel_, &SignalTablePanel::graphSignalsChanged,
            telemetryPanel_, &TelemetryPanel::SetGraphSignals);
    connect(signalTablePanel_, &SignalTablePanel::viewSecondsChanged,
            telemetryPanel_, &TelemetryPanel::SetViewSeconds);
    connect(signalTablePanel_, &SignalTablePanel::graphSignalsChanged,
            this, [this](const std::array<QStringList, 3>&) { UpdateDeviceScope(); });

    connect(controller_, &RuntimeController::storeChanged,
            this, &RuntimeTab::OnStoreChanged);

    EnsureBuiltinPresets();
    RefreshRecentCombo();
    OnStoreChanged();
}

void RuntimeTab::OnStoreChanged() {
    if (!applied_builtin_layout_) {
        // FOC graphs publish d/q currents; prefer the FOC layout when those
        // are present. SPWM demo graphs do not, so duty_u triggers the SPWM
        // layout. Only auto-applies while the layout is still untouched.
        float probe = 0.0f;
        if (controller_->Store().LatestValue("c2000_adc_a0", probe)) {
            const bool enableScope = !device_scope_enabled_;
            ApplyLayoutIfEmpty(BuiltinC2000Layout(),
                               !LayoutHasC2000Signals(signalTablePanel_->GraphSignalSets()));
            if (enableScope) {
                device_scope_enabled_ = true;
                c2000StartButton_->show();
                c2000StopButton_->show();
                UpdateDeviceScope();
            }
            applied_builtin_layout_ = true;
        } else if (controller_->Store().LatestValue("cg_id_a", probe)) {
            ApplyLayoutIfEmpty(BuiltinFocLayout());
            applied_builtin_layout_ = true;
        } else if (controller_->Store().LatestValue("foc_id", probe)) {
            ApplyLayoutIfEmpty(BuiltinNativeFocLayout());
            applied_builtin_layout_ = true;
        } else if (controller_->Store().LatestValue("duty_u", probe)) {
            ApplyLayoutIfEmpty(BuiltinSpwmLayout());
            applied_builtin_layout_ = true;
        }
    }

    // Cheap scalar read — the full Snapshot() copies every history and is far
    // too expensive for the ~30 Hz header refresh.
    const auto stats = controller_->Store().GetStatsLine();

    // Fraction of the selected serial protocol's 8N1 capacity.
    const int baud = controller_->SerialBaud();
    const double bandwidthPct =
        static_cast<double>(stats.rxBytesPerSec) * 10.0 / baud * 100.0;

    const QString statusText =
        QStringLiteral("Port: %1 | RX: %2 Hz | Bandwidth: %3% | Seq: %4 | "
                       "Good: %5 | Bad: %6 | Reject: crc %7 / hdr %8 / len %9 / "
                       "parse %10 / unknown_id %11")
            .arg(controller_->Port())
            .arg(stats.rxHz, 0, 'f', 1)
            .arg(bandwidthPct, 0, 'f', 1)
            .arg(stats.lastSeq)
            .arg(stats.goodFrames)
            .arg(stats.badFrames)
            .arg(stats.rejectCrc)
            .arg(stats.rejectHdr)
            .arg(stats.rejectLen)
            .arg(stats.rejectPayloadParse)
            .arg(stats.rejectUnknownId);
    headerLabel_->setToolTip(statusText);
    headerLabel_->setText(headerLabel_->fontMetrics().elidedText(
        statusText, Qt::ElideRight, headerLabel_->width()));
}

void RuntimeTab::OnSavePreset() {
    QString name = presetNameEdit_->text().trimmed();
    if (name.isEmpty()) {
        presetStatus_->setText(QStringLiteral("name required"));
        return;
    }
    name.replace('/', '_');

    auto settings = MakeSettings();
    const auto sets = signalTablePanel_->GraphSignalSets();
    settings.beginGroup(QStringLiteral("runtime/presets/") + name);
    for (int i = 0; i < 3; ++i) {
        settings.setValue(QStringLiteral("graph%1").arg(i + 1), sets[i]);
    }
    settings.endGroup();

    // MRU list, most recent first, deduped, capped.
    QStringList recent = settings.value(QStringLiteral("runtime/recent")).toStringList();
    recent.removeAll(name);
    recent.prepend(name);
    while (recent.size() > kMaxRecentPresets) {
        recent.removeLast();
    }
    settings.setValue(QStringLiteral("runtime/recent"), recent);

    presetStatus_->setText(QStringLiteral("saved '%1'").arg(name));
    RefreshRecentCombo();
    recentCombo_->setCurrentText(name);
}

void RuntimeTab::OnLoadBuiltinSpwm() {
    signalTablePanel_->SetGraphSignalSets(BuiltinSpwmLayout());
    ApplySpwmViewWindows();
    recentCombo_->setCurrentText(QStringLiteral("SPWM"));
    presetStatus_->setText(QStringLiteral("loaded SPWM layout"));
    applied_builtin_layout_ = true;
}

void RuntimeTab::OnLoadBuiltinFoc() {
    float nativeProbe = 0.0f;
    signalTablePanel_->SetGraphSignalSets(
        controller_->Store().LatestValue("foc_id", nativeProbe)
            ? BuiltinNativeFocLayout() : BuiltinFocLayout());
    ApplyFocViewWindows();
    recentCombo_->setCurrentText(QStringLiteral("FOC"));
    presetStatus_->setText(QStringLiteral("loaded FOC layout"));
    applied_builtin_layout_ = true;
}

void RuntimeTab::OnLoadPreset() {
    const QString name = recentCombo_->currentText();
    if (name.isEmpty()) {
        presetStatus_->setText(QStringLiteral("no preset selected"));
        return;
    }

    auto settings = MakeSettings();
    settings.beginGroup(QStringLiteral("runtime/presets/") + name);
    std::array<QStringList, 3> sets;
    for (int i = 0; i < 3; ++i) {
        sets[i] = settings.value(QStringLiteral("graph%1").arg(i + 1)).toStringList();
    }
    settings.endGroup();

    signalTablePanel_->SetGraphSignalSets(sets);
    presetStatus_->setText(QStringLiteral("loaded '%1'").arg(name));
}

void RuntimeTab::OnExportSession() {
    if (exportRunning_.load()) return;
    const QString timestamp =
        QDateTime::currentDateTime().toString(QStringLiteral("yyyyMMdd-HHmmss"));
    const QString suggestedPath =
        QDir::home().filePath(
            QStringLiteral("runtime-session-%1.jsonl").arg(timestamp));
    QString path = QFileDialog::getSaveFileName(
        this,
        QStringLiteral("Export Runtime Session"),
        suggestedPath,
        QStringLiteral("RTE Runtime Session (*.jsonl);;All Files (*)"));
    if (path.isEmpty()) {
        return;
    }
    if (QFileInfo(path).suffix().isEmpty()) {
        path += QStringLiteral(".jsonl");
    }

    RuntimeSessionMetadata metadata;
    metadata.port = controller_->Port();
    // Both TCP entry points (--tcp and a Build & Run attach override) speak
    // InverterProtocol to HostSim, so the session is a simulation over ivp
    // regardless of the configured serial protocol.
    if (controller_->HasLinkOverride() || controller_->UsingTcp()) {
        metadata.mode = QStringLiteral("simulation");
        metadata.protocol = QStringLiteral("inverter");
    } else {
        metadata.mode = controller_->IsSimulating()
                            ? QStringLiteral("simulation")
                            : QStringLiteral("device");
        metadata.protocol =
            controller_->GetProtocol() == Protocol::Legacy
                ? QStringLiteral("legacy")
                : QStringLiteral("inverter");
    }

    exportStatus_->setText(QStringLiteral("exporting\u2026"));
    controller_->FlushPendingTelemetry();
    if (exportThread_.joinable()) exportThread_.join();
    exportRunning_.store(true);
    const TelemetryStore* store = &controller_->Store();
    exportThread_ = std::jthread([this, store, path, metadata] {
        QString error;
        const bool ok = ExportRuntimeSession(path, *store, metadata, error);
        QMetaObject::invokeMethod(this, [this, path, ok, error] {
            exportRunning_.store(false);
            if (!ok) {
                exportStatus_->setText(QStringLiteral("export failed"));
                QMessageBox::critical(
                    this,
                    QStringLiteral("Export Runtime Session"),
                    QStringLiteral("Could not export the runtime session:\n%1")
                        .arg(error));
                return;
            }
            exportStatus_->setText(
                QStringLiteral("exported %1").arg(QFileInfo(path).fileName()));
        }, Qt::QueuedConnection);
    });
}

void RuntimeTab::OnClearSession() {
    QMessageBox confirmation(this);
    confirmation.setIcon(QMessageBox::Warning);
    confirmation.setWindowTitle(QStringLiteral("Clear Runtime Session"));
    confirmation.setText(
        QStringLiteral(
            "Clear all recorded telemetry, console output, and command "
            "history?\n\nThis cannot be undone."));
    auto* clearButton = confirmation.addButton(
        QStringLiteral("Clear Session"), QMessageBox::DestructiveRole);
    confirmation.addButton(QMessageBox::Cancel);
    confirmation.setDefaultButton(QMessageBox::Cancel);
    confirmation.exec();
    if (confirmation.clickedButton() != clearButton) {
        return;
    }

    controller_->ClearSession();
    exportStatus_->setText(QStringLiteral("session cleared"));
}

void RuntimeTab::RefreshRecentCombo() {
    auto settings = MakeSettings();
    const QStringList recent =
        settings.value(QStringLiteral("runtime/recent")).toStringList();
    recentCombo_->clear();
    recentCombo_->addItem(QStringLiteral("load recent..."));
    recentCombo_->addItems(recent);
}

void RuntimeTab::LoadAutosave() {
    auto settings = MakeSettings();
    settings.beginGroup(QStringLiteral("runtime/autosave"));
    std::array<QStringList, 3> sets;
    for (int i = 0; i < 3; ++i) {
        sets[i] = settings.value(QStringLiteral("graph%1").arg(i + 1)).toStringList();
    }
    settings.endGroup();
    signalTablePanel_->SetGraphSignalSets(sets);
}

void RuntimeTab::SaveAutosave() {
    auto settings = MakeSettings();
    const auto sets = signalTablePanel_->GraphSignalSets();
    settings.beginGroup(QStringLiteral("runtime/autosave"));
    for (int i = 0; i < 3; ++i) {
        settings.setValue(QStringLiteral("graph%1").arg(i + 1), sets[i]);
    }
    settings.endGroup();
}

void RuntimeTab::OnSaveFramKeys() {
    const QString path = QFileDialog::getSaveFileName(
        this,
        QStringLiteral("Save FRAM Keys"),
        QDir::home().filePath(QStringLiteral("fram-keys.json")),
        QStringLiteral("JSON (*.json);;All Files (*)"));
    if (path.isEmpty()) {
        return;
    }

    QString error;
    if (!framKeysManager_->SaveToFile(path, error)) {
        QMessageBox::critical(
            this,
            QStringLiteral("Save FRAM Keys"),
            QStringLiteral("Could not save FRAM keys:\n%1").arg(error));
        return;
    }
    exportStatus_->setText(QStringLiteral("saved FRAM keys to %1")
                               .arg(QFileInfo(path).fileName()));
}

void RuntimeTab::OnLoadFramKeys() {
    const QString path = QFileDialog::getOpenFileName(
        this,
        QStringLiteral("Load FRAM Keys"),
        QDir::homePath(),
        QStringLiteral("JSON (*.json);;All Files (*)"));
    if (path.isEmpty()) {
        return;
    }

    const bool clearFirst =
        QMessageBox::question(
            this,
            QStringLiteral("Load FRAM Keys"),
            QStringLiteral("Delete all existing FRAM keys before loading?\n\n"
                           "Choose No to merge the file with existing keys."),
            QMessageBox::Yes | QMessageBox::No,
            QMessageBox::No) == QMessageBox::Yes;

    QString error;
    const bool ok = framKeysManager_->LoadFromFile(path, clearFirst, error);
    if (!ok) {
        QMessageBox::critical(
            this,
            QStringLiteral("Load FRAM Keys"),
            QStringLiteral("Could not load FRAM keys:\n%1").arg(error));
        return;
    }
    exportStatus_->setText(error);
}

}  // namespace NodeGUI::runtime
