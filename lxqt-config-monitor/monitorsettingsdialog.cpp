/*
    Copyright (C) 2013  Hong Jen Yee (PCMan) <pcman.tw@gmail.com>
    Copyright (C) 2014  P.L. Lucas <selairi@gmail.com>

    This program is free software; you can redistribute it and/or modify
    it under the terms of the GNU General Public License as published by
    the Free Software Foundation; either version 2 of the License, or
    (at your option) any later version.

    This program is distributed in the hope that it will be useful,
    but WITHOUT ANY WARRANTY; without even the implied warranty of
    MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
    GNU General Public License for more details.

    You should have received a copy of the GNU General Public License along
    with this program; if not, write to the Free Software Foundation, Inc.,
    51 Franklin Street, Fifth Floor, Boston, MA 02110-1301 USA.
*/

#include "monitorsettingsdialog.h"

#include "monitorwidget.h"
#include "monitor.h"
#include "timeoutdialog.h"
#include "monitorpicture.h"
#include "settingsdialog.h"
#include "fastmenu.h"
#include "kscreenutils.h"

#include <KScreen/Output>
#include <KScreen/Mode>
#include <QJsonObject>
#include <QJsonArray>
#include <LXQt/Settings>
#include <QJsonDocument>
#include <QFile>
#include <QDir>
#include <QFileInfo>
#include <QMessageBox>
#include <QTabWidget>
#include <QDateTime>
#include <QDebug>
#include <QString>
#include <QPushButton>
#include <lxqtautostartentry.h>

#include <XdgDirs>

#include <algorithm>

using namespace Qt::Literals::StringLiterals;

MonitorSettingsDialog::MonitorSettingsDialog() :
    QDialog(nullptr, Qt::WindowFlags())
{
    ui.setupUi(this);

    KScreenUtils::getConfig([this] (KScreen::ConfigPtr config) {
        qDebug() << "Connecting to KScreen...";
        if (config && config->screen()) {
            mOldConfig = config->clone();
            loadConfiguration(config);
            // After loadConfiguration(), as a single monitor is made primary there, as it is when saved.
            const QList<MonitorSettings> running = monitorSettings(mConfig);
            // A profile can run without being the current config, e.g. applied from the profiles dialog.
            mUnsaved = std::ranges::none_of(savedProfiles(), [&](const MonitorSavedSettings &saved) {
                return sameMonitors(saved.monitors, running);
            });
            updateButtons(false);
        }
        else if(!config) {
            // Show info under wlroots based compositors
            if (QGuiApplication::platformName() == QLatin1String("wayland")) {
                QMessageBox::warning(this,
                                     tr("Platform Unsupported"),
                                     tr("LXQt monitor settings are currently unsupported under this wayland compositor.\n\nYou can configure your monitor(s) with kanshi."));
            }
            else {
                qDebug() << "Error: Config is invalid, probably backend couldn't load";
            }
            exit(1);
        }
        else {
            qDebug() << "Error: No screen in the configuration, broken backend";
            exit(2);
        }
    });

    updateButtons(false);

    connect(ui.buttonBox, &QDialogButtonBox::clicked, [&] (QAbstractButton *button) {
        if (ui.buttonBox->standardButton(button) == QDialogButtonBox::Apply)
            applyConfiguration(false);
        if (ui.buttonBox->standardButton(button) == QDialogButtonBox::Save) {
            applyConfiguration(true);
        }

    });

    connect(ui.settingsButton, &QToolButton::clicked, this, &MonitorSettingsDialog::showSettingsDialog);

    // also make sure that widgets are shown completely (a Qt bug under Wayland?)
    LXQt::Settings settings(QStringLiteral("lxqt-config-monitor"));
    resize(sizeHint().expandedTo(settings.value(QStringLiteral("size")).toSize().expandedTo(QSize(600, 400))));
}

MonitorSettingsDialog::~MonitorSettingsDialog()
{
}

void MonitorSettingsDialog::loadConfiguration(KScreen::ConfigPtr config)
{
    if (mConfig == config)
        return;

    mConfig = config;

    MonitorPictureDialog *monitorPicture = nullptr;
    FastMenu *fastMenu = nullptr;
    const QList<KScreen::OutputPtr> outputs = KScreenUtils::sortedOutputs(mConfig);

    int nMonitors = 0;
    for (const KScreen::OutputPtr &output : outputs) {
        if (output->isConnected())
            nMonitors++;

        if (nMonitors > 1) {
            fastMenu = new FastMenu(config, this);
            // Queued, as a rejected change replaces the fast menu while it is emitting.
            connect(fastMenu, &FastMenu::applyRequested, this, [this] { applyConfiguration(false); }, Qt::QueuedConnection);
            ui.monitorList->addItem(tr("Fast Menu"));
            ui.stackedWidget->addWidget(fastMenu);

            monitorPicture = new MonitorPictureDialog(config, this);
            ui.monitorList->addItem(tr("Set position"));
            ui.stackedWidget->addWidget(monitorPicture);
            break;
        }
    }

    QList<MonitorWidget*> monitors;

    for (const KScreen::OutputPtr &output : outputs) {
        if (output->isConnected()) {
            MonitorWidget *monitor = new MonitorWidget(output, mConfig, this);
            const KScreenUtils::Identity identity = KScreenUtils::identity(output);
            QString monitorName = identity.name + QStringLiteral(" ") + identity.vendor;
            if(monitorName.trimmed().size() > 0)
                monitorName = QStringLiteral("(") + monitorName + QStringLiteral(")");
            ui.monitorList->addItem(output->name() + QStringLiteral(" ") + monitorName);
            ui.stackedWidget->addWidget(monitor);
            monitors.append(monitor);
        }
    }

    for(const MonitorWidget *monitor1 : std::as_const(monitors)) {
        for(const MonitorWidget *monitor : std::as_const(monitors)) {
            if(monitor != monitor1)
                connect(monitor, &MonitorWidget::primaryOutputChanged, monitor1, &MonitorWidget::onPrimaryOutputChanged);
        }
    }

    if (monitorPicture)
        monitorPicture->setScene(monitors);

    ui.monitorList->setCurrentRow(0);

    // Connected only now, as creating the widgets can change the outputs.
    for (const KScreen::OutputPtr &output : outputs) {
        for (auto changed : {&KScreen::Output::isEnabledChanged, &KScreen::Output::posChanged,
                             &KScreen::Output::currentModeIdChanged, &KScreen::Output::rotationChanged,
                             &KScreen::Output::scaleChanged, &KScreen::Output::priorityChanged})
            connect(output.data(), changed, this, [this] { updateButtons(true); });
    }
}

void MonitorSettingsDialog::applyConfiguration(bool saveConfigOk)
{
    if( KScreenUtils::applyConfig(mConfig, mOldConfig) ) {
        mOldConfig = mConfig->clone();
        mUnsaved = !saveConfigOk;
        if (saveConfigOk)
            saveConfiguration(mConfig);
        // Shows what was really applied, e.g. labwc can move a monitor it places itself.
        KScreenUtils::getConfig([this] (KScreen::ConfigPtr config) {
            if (config && config->screen()) {
                mOldConfig = config;
                reloadConfiguration();
            }
        });
    }
    else if (KScreenUtils::canApply(mConfig)) {
        // It could be applied, so the user rejected it and the monitors are back on mOldConfig.
        reloadConfiguration();
    }
}

void MonitorSettingsDialog::reloadConfiguration()
{
    const int row = ui.monitorList->currentRow();
    // Only monitor pages have tabs.
    const QTabWidget *tabs = ui.stackedWidget->currentWidget() ? ui.stackedWidget->currentWidget()->findChild<QTabWidget *>() : nullptr;
    const int tab = tabs ? tabs->currentIndex() : 0;
    ui.monitorList->clear();
    while (QWidget *page = ui.stackedWidget->widget(0)) {
        ui.stackedWidget->removeWidget(page);
        page->deleteLater();
    }
    loadConfiguration(mOldConfig->clone());
    ui.monitorList->setCurrentRow(row);
    if (QTabWidget *newTabs = ui.stackedWidget->currentWidget() ? ui.stackedWidget->currentWidget()->findChild<QTabWidget *>() : nullptr)
        newTabs->setCurrentIndex(tab);

    updateButtons(false);
}

void MonitorSettingsDialog::accept()
{
    saveSize();
    QDialog::accept();
}

void MonitorSettingsDialog::reject()
{
    saveSize();
    QDialog::reject();
}

QList<MonitorSettings> MonitorSettingsDialog::monitorSettings(const KScreen::ConfigPtr &config)
{
    QList<MonitorSettings> currentSettings;
    const KScreen::OutputList outputs = config->outputs();
    for (const KScreen::OutputPtr &output : outputs) {
        MonitorSettings monitor;
        monitor.name = output->name();
        monitor.hash = KScreenUtils::monitorHash(output);
        monitor.connected = output->isConnected();
        if ( output->isConnected() ) {
            monitor.enabled = output->isEnabled();
            monitor.primary = (output->priority() == 1);
            monitor.xPos = output->pos().x();
            monitor.yPos = output->pos().y();
            monitor.currentMode = output->currentModeId();
            if (output->currentMode()) {
                monitor.currentModeWidth = output->currentMode()->size().width();
                monitor.currentModeHeight = output->currentMode()->size().height();
                monitor.currentModeRate = output->currentMode()->refreshRate();
            }
            monitor.rotation = output->rotation();
            // Not on X11, where it is always 1 and would reset a Wayland scale with the same layout.
            if (KScreenUtils::supportsScale())
                monitor.scale = output->scale();
        }
        currentSettings.append(monitor);
    }
    return currentSettings;
}

QList<MonitorSavedSettings> MonitorSettingsDialog::savedProfiles()
{
    LXQt::Settings settings(QStringLiteral("lxqt-config-monitor"));
    QList<MonitorSavedSettings> monitors;
    settings.beginGroup(QStringLiteral("SavedConfigs"));
    loadMonitorSettings(settings, monitors);
    settings.endGroup();
    return monitors;
}

void MonitorSettingsDialog::saveConfiguration(KScreen::ConfigPtr config)
{
    const QList<MonitorSettings> currentSettings = monitorSettings(config);

    LXQt::Settings settings(QStringLiteral("lxqt-config-monitor"));
    settings.beginGroup(QStringLiteral("currentConfig"));
    saveMonitorSettings(settings, currentSettings);
    settings.endGroup();

    QList<MonitorSavedSettings> monitors;
    settings.beginGroup(QStringLiteral("SavedConfigs"));
    loadMonitorSettings(settings, monitors);
    qDebug() << "[ MonitorSettingsDialog::saveConfiguration] # monitors Read:" << monitors.size();
    MonitorSavedSettings monitor;
    monitor.name = QDateTime::currentDateTime().toString();
    monitor.date = QDateTime::currentDateTime().toString(Qt::ISODate);
    monitor.monitors = currentSettings;
    monitors.append(monitor);
    saveMonitorSettings(settings, monitors);
    qDebug() << "[ MonitorSettingsDialog::saveConfiguration] # monitors Write:" << monitors.size();
    settings.endGroup();

    LXQt::AutostartEntry autoStart;
    XdgDesktopFile desktopFile;
    const QStringList dirs = XdgDirs::dataDirs();
    auto it = dirs.cbegin();
    for ( ;it != dirs.cend(); ++it) {
        const QString fn = *it + "/applications/lxqt-config-monitor-autostart.desktop"_L1;
        if (QFile::exists(fn))
            if (desktopFile.load(fn)) {
                autoStart.setFile(desktopFile);
                autoStart.commit();
                break;
            }
        }
        if (it == dirs.cend()) {
            qWarning() << "[ MonitorSettingsDialog::saveConfiguration] # LXQt Config Monitor autostart file not found";
        }
}

void MonitorSettingsDialog::showSettingsDialog()
{
    QByteArray configName = qgetenv("LXQT_SESSION_CONFIG");

    if (configName.isEmpty())
        configName = "MonitorSettings";

    LXQt::Settings settings(QString::fromLocal8Bit(configName));

    SettingsDialog settingsDialog(tr("Profiles"), &settings, mConfig, this);
    settingsDialog.exec();
}

void MonitorSettingsDialog::updateButtons(bool edited)
{
    ui.buttonBox->button(QDialogButtonBox::Apply)->setEnabled(edited);
    ui.buttonBox->button(QDialogButtonBox::Save)->setEnabled(edited || mUnsaved);
}

void MonitorSettingsDialog::saveSize()
{
    LXQt::Settings settings(QStringLiteral("lxqt-config-monitor"));
    settings.setValue(QStringLiteral("size"), size());
}
