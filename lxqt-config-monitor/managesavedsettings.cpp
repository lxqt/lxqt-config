/*
    Copyright (C) 2015  P.L. Lucas <selairi@gmail.com>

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


#include "managesavedsettings.h"
#include "loadsettings.h"
#include "configure.h"
#include "monitor.h"
#include "kscreenutils.h"
#include <QDebug>
#include <QInputDialog>
#include <QMessageBox>
#include <QDateTime>

Q_DECLARE_METATYPE(MonitorSavedSettings)

ManageSavedSettings::ManageSavedSettings(LXQt::Settings * applicationSettings, KScreen::ConfigPtr config, QWidget * parent)
    : QDialog(parent)
{

    this->applicationSettings = applicationSettings;
    this->config = config;

    ui.setupUi(this);

    connect(ui.allConfigs,       &QListWidget::itemSelectionChanged, this, &ManageSavedSettings::showSelectedConfig);
    connect(ui.allConfigs,       &QListWidget::itemDoubleClicked,    this, &ManageSavedSettings::onApplyItem);
    connect(ui.deletePushButton, &QPushButton::clicked,              this, &ManageSavedSettings::onDeleteItem);
    connect(ui.renamePushButton, &QPushButton::clicked,              this, &ManageSavedSettings::onRenameItem);

    loadSettings();
}

void ManageSavedSettings::showSelectedConfig()
{
    QListWidgetItem * currItem = ui.allConfigs->currentItem();
    if (currItem == nullptr)
        return;

    QVariant v = currItem->data(Qt::UserRole);
    MonitorSavedSettings o = v.value<MonitorSavedSettings>();
    QString text;
    for(int i=0; i < o.monitors.size(); i++)
    {
        MonitorSettings setting = o.monitors[i];
        if(!setting.connected)
            continue;

        text += QStringLiteral("<b>%1:</b><br/>").arg(setting.name);
        text += QStringLiteral("&nbsp;%1<br/>").arg(tr("Mode: %1x%2").arg(setting.currentModeWidth).arg(setting.currentModeHeight));
        text += QStringLiteral("&nbsp;%1<br/>").arg(tr("Rate: %1 Hz").arg(setting.currentModeRate));
        switch(setting.rotation) {
        case KScreen::Output::Rotation::None:
            text += QStringLiteral("&nbsp;%1<br/>").arg(tr("Rotation: %1").arg(tr("None")));
            break;
        case KScreen::Output::Rotation::Left:
            text += QStringLiteral("&nbsp;%1<br/>").arg(tr("Rotation: %1").arg(tr("Left")));
            break;
        case KScreen::Output::Rotation::Inverted:
            text += QStringLiteral("&nbsp;%1<br/>").arg(tr("Rotation: %1").arg(tr("Inverted")));
            break;
        case KScreen::Output::Rotation::Right:
            text += QStringLiteral("&nbsp;%1<br/>").arg(tr("Rotation: %1").arg(tr("Right")));
            break;
        }
        text += QStringLiteral("&nbsp;%1<br/>").arg(tr("Position: %1x%2").arg(setting.xPos).arg(setting.yPos));
        text += QStringLiteral("&nbsp;%1<br/>").arg(tr("Primary: %1").arg(setting.primary?tr("Yes"):tr("No")));
        text += QStringLiteral("&nbsp;%1<br/>").arg(tr("Enabled: %1").arg(setting.enabled?tr("Yes"):tr("No")));
    }
    text += QLatin1String("<br/>");
    ui.selectedSettingsTextEdit->setText(text);
}

bool ManageSavedSettings::isHardwareCompatible(const MonitorSavedSettings &settings)
{
    const KScreen::OutputList outputs = config->outputs();
    for (const KScreen::OutputPtr &output : outputs)
    {
        bool ok = false;
        for (int i = 0; i < settings.monitors.size(); i++)
        {
            MonitorSettings o = settings.monitors[i];
            if(o.name != output->name())
                continue;
            if(!KScreenUtils::canBeMonitor(o.hash, output))
                return false;
            ok = true;
            break;
        }

        if(!ok)
            return false;
    }
    return true;
}

void ManageSavedSettings::onDeleteItem()
{
    if (ui.allConfigs->currentItem() == nullptr)
        return;

    QVariant v = ui.allConfigs->currentItem()->data(Qt::UserRole);
    MonitorSavedSettings obj = v.value<MonitorSavedSettings>();

    LXQt::Settings settings(QStringLiteral("lxqt-config-monitor"));
    QList<MonitorSavedSettings> monitors;
    settings.beginGroup(QStringLiteral("SavedConfigs"));
    loadMonitorSettings(settings, monitors);
    for (int i = 0; i < monitors.size(); i++)
    {
        MonitorSavedSettings o = monitors[i];
        if (o == obj)
        {
            monitors.removeAt(i);
            break;
        }
    }
    saveMonitorSettings(settings, monitors);

    settings.endGroup();

    loadSettings();
}

void ManageSavedSettings::onRenameItem()
{
    if (ui.allConfigs->currentItem() == nullptr)
        return;

    QVariant v = ui.allConfigs->currentItem()->data(Qt::UserRole);
    MonitorSavedSettings obj = v.value<MonitorSavedSettings>();
    bool ok;
    QString configName = QInputDialog::getText(this, tr("Rename"), tr("Name:"),
                         QLineEdit::Normal,
                         obj.name, &ok);
    if (!ok || configName.isEmpty())
        return;

    LXQt::Settings settings(QStringLiteral("lxqt-config-monitor"));
    QList<MonitorSavedSettings> monitors;
    settings.beginGroup(QStringLiteral("SavedConfigs"));
    loadMonitorSettings(settings, monitors);
    for (int i = 0; i < monitors.size(); i++)
    {
        MonitorSavedSettings o = monitors[i];
        if (o == obj)
        {
            monitors.removeAt(i);
            obj.name = configName;
            monitors.append(obj);
            break;
        }
    }
    saveMonitorSettings(settings, monitors);

    settings.endGroup();

    loadSettings();
}

void ManageSavedSettings::onApplyItem()
{
    if (ui.allConfigs->currentItem() == nullptr)
        return;

    QVariant v = ui.allConfigs->currentItem()->data(Qt::UserRole);
    MonitorSavedSettings settings = v.value<MonitorSavedSettings>();

    if (!isHardwareCompatible(settings))
    {
        QMessageBox::information(this, tr("Profile Activation Failed"),
            tr("The selected profile cannot be applied with currently active monitors.\n\n"
               "Please choose from the highlighted configurations."));
        return;
    }

    applySettings(config, settings.monitors);
}

void ManageSavedSettings::loadSettings()
{
    ui.allConfigs->clear();
    //ui.hardwareCompatibleConfigs->clear();
    LXQt::Settings settings(QStringLiteral("lxqt-config-monitor"));
    QList<MonitorSavedSettings> monitors;
    settings.beginGroup(QStringLiteral("SavedConfigs"));
    loadMonitorSettings(settings, monitors);
    settings.endGroup();
    for(const MonitorSavedSettings& o : std::as_const(monitors))
    {
        QListWidgetItem *item = new QListWidgetItem(o.name + QStringLiteral(" - ") + o.date, ui.allConfigs);
        QVariant var;
        var.setValue(o);
        item->setData(Qt::UserRole, var);
        if (isHardwareCompatible(o))
        {
            QFont font = ui.allConfigs->font();
            font.setBold(true);
            item->setData(Qt::FontRole, font);
        }
    }
}
