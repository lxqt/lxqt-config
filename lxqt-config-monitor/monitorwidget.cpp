/*
    Copyright (C) 2014  P.L. Lucas <selairi@gmail.com>
    Copyright (C) 2014  Hong Jen Yee (PCMan) <pcman.tw@gmail.com>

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

#include "monitorwidget.h"
#include "kscreenutils.h"

#include <QComboBox>
#include <QStringBuilder>
#include <QDialogButtonBox>
#include <KScreen/Mode>
#include <KScreen/EDID>

#include <algorithm>

QString modeToString(KScreen::ModePtr mode)
{
    // mode->name() can be anything, not just widthxheight. eg if added with cvt.
    return QStringLiteral("%1x%2").arg(mode->size().width()).arg(mode->size().height());
}

KScreen::OutputPtr getOutputById(int id, KScreen::OutputList outputs)
{
    for (const KScreen::OutputPtr &output : outputs)
        if (output->id() == id)
            return output;

    return KScreen::OutputPtr(nullptr);
}

KScreen::ModePtr getModeById(QString id, KScreen::ModeList modes)
{
    for (const KScreen::ModePtr &mode : modes)
        if (mode->id() == id)
            return mode;

    return KScreen::ModePtr(nullptr);
}

static bool sizeBiggerThan(const KScreen::ModePtr &modeA, const KScreen::ModePtr &modeB)
{
    QSize sizeA = modeA->size();
    QSize sizeB = modeB->size();
    //return sizeA.width() * sizeA.height() > sizeB.width() * sizeB.height();
    return sizeA.width() > sizeB.width() || (sizeA.width() == sizeB.width() && sizeA.height() > sizeB.height());
}


MonitorWidget::MonitorWidget(KScreen::OutputPtr output, KScreen::ConfigPtr config, QWidget* parent) :
    QGroupBox(parent)
{
    this->output = output;
    this->config = config;

    ui.setupUi(this);

    ui.enabledCheckbox->setChecked(output->isEnabled());

    QList <KScreen::ModePtr> modeList = output->modes().values();

    // Remove duplicate sizes
    QMap<QString, KScreen::ModePtr> noDuplicateModes;
    for(const KScreen::ModePtr &mode : std::as_const(modeList)) {
        if( noDuplicateModes.keys().contains(modeToString(mode)) ) {
            KScreen::ModePtr actual = noDuplicateModes[modeToString(mode)];
            bool isActualPreferred = output->preferredModes().contains(actual->id());
            bool isModePreferred = output->preferredModes().contains(mode->id());
            if( ( mode->refreshRate() > actual->refreshRate() && !isActualPreferred ) || isModePreferred )
                noDuplicateModes[modeToString(mode)] = mode;
        }
        else
            noDuplicateModes[modeToString(mode)] = mode;
    }

    // Sort modes by size
    modeList = noDuplicateModes.values();
    std::sort(modeList.begin(), modeList.end(), sizeBiggerThan);

    // Add each mode to the list
    for (const KScreen::ModePtr &mode : std::as_const(modeList)) {
        ui.resolutionCombo->addItem(modeToString(mode), mode->id());
        if(output->preferredModes().contains(mode->id())) {
            // Make bold preferredModes
            QFont font = ui.resolutionCombo->font();
            font.setBold(true);
            ui.resolutionCombo->setItemData(ui.resolutionCombo->count()-1, font, Qt::FontRole);
        }
    }
    // Select actual mode in list, by size, as only one mode of each size was kept above
    if (output->currentMode()) {
        const int idx = ui.resolutionCombo->findText(modeToString(output->currentMode()));
        if (idx >= 0)
            ui.resolutionCombo->setCurrentIndex(idx);
    }
    // Connected only now, so that showing the current mode doesn't change it
    connect(ui.resolutionCombo, &QComboBox::currentIndexChanged, this, &MonitorWidget::onResolutionChanged);
    updateRefreshRates();


    // Update EDID information
    // KScreen doesn't make much public but that's ok...
    KScreen::Edid* edid = output->edid();
    const KScreenUtils::Identity identity = KScreenUtils::identity(output);
    QString info;
    if (edid && edid->isValid()) {
        info = tr("Name: %1\n").arg(edid->name()) %
            tr("Vendor: %1\n").arg(edid->vendor()) %
            tr("Serial: %1\n").arg(edid->serial()) %
            tr("Display size: %1cm x %2cm\n").arg(edid->width()).arg(edid->height()) %
            tr("Serial number: %1\n").arg(edid->serial()) %
            tr("EISA device ID: %1\n").arg(edid->eisaId());
    }
    else if (!identity.name.isEmpty() || !identity.vendor.isEmpty()) {
        // Without EDID, e.g. under wlroots based compositors
        info = tr("Name: %1\n").arg(identity.name) %
            tr("Vendor: %1\n").arg(identity.vendor) %
            tr("Serial: %1\n").arg(identity.serial) %
            tr("Display size: %1cm x %2cm\n").arg(output->sizeMm().width() / 10).arg(output->sizeMm().height() / 10);
    }
    if (!info.isEmpty()) {
        ui.outputInfoLabel->setText(info);
        ui.outputInfoLabel->setTextInteractionFlags(Qt::TextSelectableByMouse);
    }

    if (config->connectedOutputs().count() == 1) {
        setOnlyMonitor(true);
        // There isn't always a primary output. Gross.
        output->setPriority(1);
    }

    ui.xPosSpinBox->setValue(output->pos().x());
    ui.yPosSpinBox->setValue(output->pos().y());

    // Behavior chooser
    if (!KScreenUtils::supportsPrimary()) {
        ui.behaviorCombo->setCurrentIndex(ExtendDisplay);
        ui.behaviorCombo->hide();
    }
    else if (config->primaryOutput() == output)
        ui.behaviorCombo->setCurrentIndex(PrimaryDisplay);
    else
        ui.behaviorCombo->setCurrentIndex(ExtendDisplay);

    const bool scalable = KScreenUtils::supportsScale();
    ui.scaleLabel->setVisible(scalable);
    ui.scaleSpinBox->setVisible(scalable);
    ui.scaleSpinBox->setValue(output->scale());

    // Insert orientations
    ui.orientationCombo->addItem(tr("None"), KScreen::Output::None);
    ui.orientationCombo->addItem(tr("Left"), KScreen::Output::Left);
    ui.orientationCombo->addItem(tr("Right"), KScreen::Output::Right);
    ui.orientationCombo->addItem(tr("Inverted"), KScreen::Output::Inverted);
    switch(output->rotation()) {
    case KScreen::Output::None:
        ui.orientationCombo->setCurrentIndex(0);
        break;
    case KScreen::Output::Left:
        ui.orientationCombo->setCurrentIndex(1);
        break;
    case KScreen::Output::Right:
        ui.orientationCombo->setCurrentIndex(2);
        break;
    case KScreen::Output::Inverted:
        ui.orientationCombo->setCurrentIndex(3);
        break;
    default:
        break;
    }

    connect(ui.enabledCheckbox,  &QCheckBox::toggled,             this, &MonitorWidget::updateControls);
    connect(ui.enabledCheckbox,  &QCheckBox::toggled,             this, &MonitorWidget::onEnabledChanged);
    connect(ui.behaviorCombo,    &QComboBox::currentIndexChanged, this, &MonitorWidget::onBehaviorChanged);
    connect(ui.xPosSpinBox,      &QSpinBox::valueChanged,         this, &MonitorWidget::onPositionChanged);
    connect(ui.yPosSpinBox,      &QSpinBox::valueChanged,         this, &MonitorWidget::onPositionChanged);
    connect(ui.orientationCombo, &QComboBox::currentIndexChanged, this, &MonitorWidget::onOrientationChanged);
    connect(ui.scaleSpinBox,     &QDoubleSpinBox::valueChanged,   this, [this] (double scale) { this->output->setScale(scale); });

    // Force update behavior visibility
    onBehaviorChanged(ui.behaviorCombo->currentIndex());
}

MonitorWidget::~MonitorWidget()
{
}

void MonitorWidget::onEnabledChanged(bool enabled)
{
    output->setEnabled(enabled);

    // If we're enabling a disabled output for the first time
    if (enabled && !output->currentMode()) {
        // order here matters
        onResolutionChanged(ui.resolutionCombo->currentIndex());
        onOrientationChanged(ui.orientationCombo->currentIndex());
        onBehaviorChanged(ui.behaviorCombo->currentIndex());

        // Its position isn't known, and 0,0 would cover another monitor, so it goes right of the others.
        int x = 0;
        const KScreen::OutputList outputs = config->outputs();
        for (const KScreen::OutputPtr &other : outputs) {
            if (other != output && other->isEnabled())
                x = std::max(x, other->pos().x() + KScreenUtils::logicalWidth(other));
        }
        ui.xPosSpinBox->setValue(x);
        ui.yPosSpinBox->setValue(0);
    }
    emit settingsChanged();
}

void MonitorWidget::onOrientationChanged(int /* idx */)
{
    output->setRotation((KScreen::Output::Rotation) ui.orientationCombo->currentData().toInt(0));
    emit settingsChanged();
}

void MonitorWidget::onBehaviorChanged(int idx)
{
    // Behavior should match the index of the selected element
    updateControls();

    output->setPriority(idx == PrimaryDisplay ? 1 : 0);
    if(idx == PrimaryDisplay)
        emit primaryOutputChanged(this);
    emit settingsChanged();
}

void MonitorWidget::onPositionChanged(int /* value */)
{
    output->setPos(QPoint(ui.xPosSpinBox->value(), ui.yPosSpinBox->value()));
    emit settingsChanged();
}

void MonitorWidget::onResolutionChanged(int /* index */)
{
    output->setCurrentModeId(ui.resolutionCombo->currentData().toString());
    updateRefreshRates();
    emit settingsChanged();
}

void MonitorWidget::onRateChanged(int /* index */)
{
    output->setCurrentModeId(ui.rateCombo->currentData().toString());
    emit settingsChanged();
}

void MonitorWidget::updateRefreshRates()
{
    disconnect(ui.rateCombo, &QComboBox::currentIndexChanged, this, &MonitorWidget::onRateChanged);
    ui.rateCombo->clear();

    if (output->modes().size() < 0)
        return;

    KScreen::ModePtr selectedMode = output->currentMode();
    if (selectedMode) {
        const auto modes = output->modes();
        for (const KScreen::ModePtr &mode : modes)
            if (mode->size() == selectedMode->size())
                ui.rateCombo->addItem(tr("%1 Hz").arg(mode->refreshRate()), mode->id());

        int idx = ui.rateCombo->findData(selectedMode->id());
        if (idx >= 0)
            ui.rateCombo->setCurrentIndex(idx);
    }

    connect(ui.rateCombo, &QComboBox::currentIndexChanged, this, &MonitorWidget::onRateChanged);
    emit settingsChanged();
}

void MonitorWidget::setOnlyMonitor(bool isOnlyMonitor)
{
    mOnlyMonitor = isOnlyMonitor;
    ui.enabledCheckbox->setEnabled(!isOnlyMonitor);
    if(isOnlyMonitor) {
        ui.xPosSpinBox->setValue(0);
        ui.yPosSpinBox->setValue(0);
    }
    updateControls();
}

void MonitorWidget::updateControls()
{
    const bool enabled = ui.enabledCheckbox->isChecked();
    // A single monitor has no position to set.
    const bool movable = !mOnlyMonitor && ui.behaviorCombo->currentIndex() == ExtendDisplay;

    ui.resolutionLabel->setEnabled(enabled);
    ui.resolutionCombo->setEnabled(enabled);
    ui.rateLabel->setEnabled(enabled);
    ui.rateCombo->setEnabled(enabled);
    ui.behaviorCombo->setEnabled(enabled && !mOnlyMonitor);
    ui.positionLabel->setEnabled(enabled);
    ui.xPosSpinBox->setEnabled(enabled);
    ui.yPosSpinBox->setEnabled(enabled);
    ui.orientationLabel->setEnabled(enabled);
    ui.orientationCombo->setEnabled(enabled);
    ui.scaleLabel->setEnabled(enabled);
    ui.scaleSpinBox->setEnabled(enabled);

    ui.positionLabel->setVisible(movable);
    ui.xPosSpinBox->setVisible(movable);
    ui.yPosSpinBox->setVisible(movable);
}

void MonitorWidget::onPrimaryOutputChanged(MonitorWidget *widget)
{
    if(widget == this)
        return;
    ui.behaviorCombo->setCurrentIndex(ExtendDisplay);
}
