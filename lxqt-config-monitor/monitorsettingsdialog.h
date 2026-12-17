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

#ifndef MONITORSETTINGSDIALOG_H
#define MONITORSETTINGSDIALOG_H

#include "ui_monitorsettingsdialog.h"
#include "timeoutdialog.h"
#include "monitor.h"

#include <QDialog>
#include <QTimer>
#include <KScreen/Config>

class MonitorSettingsDialog : public QDialog
{
    Q_OBJECT

public:
    MonitorSettingsDialog();
    ~MonitorSettingsDialog() override;

    void accept() override;
    void reject() override;

private:
    void applyConfiguration(bool saveConfigOk);
    void cancelConfiguration();
    void saveSize();
    void updateButtons(bool edited);

private Q_SLOTS:
    void loadConfiguration(KScreen::ConfigPtr config);
    void showSettingsDialog();

private:
    void saveConfiguration(KScreen::ConfigPtr config);
    static QList<MonitorSettings> monitorSettings(const KScreen::ConfigPtr &config);
    static QList<MonitorSavedSettings> savedProfiles();

    /** Drops the changes in the widgets and shows mOldConfig again.
     */
    void reloadConfiguration();

    Ui::MonitorSettingsDialog ui;

    // Configutarions
    KScreen::ConfigPtr mOldConfig;
    KScreen::ConfigPtr mConfig;

    // The applied configuration isn't saved as a profile.
    bool mUnsaved = false;
};

#endif // MONITORSETTINGSDIALOG_H
