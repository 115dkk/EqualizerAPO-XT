/*
	This file is part of EqualizerAPO, a system-wide equalizer.
	Copyright (C) 2024  Jonas Thedering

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

#include "stdafx.h"
#include <devices/DeviceAPOInfo.h>
#include <services/logging/Logging.h>
#include <services/registry/WindowsRegistry.h>
#include <services/registry/RegistryPaths.h>
#include <services/registry/RegistrySettings.h>
#include <services/windows/WindowsService.h>
#include "services/install/ApoRegistration.h"
#include <platform/windows/Win32Resource.h>
#include "platform/qt/ScrollBarPolicy.h"
#include <QDir>
#include <QPropertyAnimation>
#include <QScreen>
#include <QStyle>
#include <QStyleOptionButton>
#include <devices/AsioAPOInfo.h>
#include <devices/DevicePlan.h>
#include <devices/DeviceChange.h>
#include <devices/VoicemeeterAPOInfo.h>
#include "ResidentHostLauncher.h"
#include "../version.h"
#include "DeviceCaption.h"
#include "DeviceListDelegate.h"
#include "DisclosureHeader.h"
#include "SkinButton.h"
#include "DeviceSelector.h"
#include "platform/qt/MotionPreference.h"

namespace
{
	// The wait-time combo's rows against the share of the buffer period
	// the record stores (25, 50, 75).
	unsigned deadlinePercentForIndex(int index)
	{
		return index == 1 ? 50u : (index == 2 ? 75u : 25u);
	}

	int deadlineIndexForPercent(unsigned percent)
	{
		return percent == 50 ? 1 : (percent == 75 ? 2 : 0);
	}
}

DeviceSelector::DeviceSelector(QWidget* parent)
	: QDialog(parent)
{
	ignoreConvolutionSilenceStored = readIgnoreConvolutionSilence(systemRegistry());
	parallelConvolutionStored = readParallelConvolution(systemRegistry());
	setupChrome();

	try
	{
		QTreeWidgetItem* outputNode = new QTreeWidgetItem(ui.deviceTreeWidget, QStringList(tr("Playback devices")));
		outputNode->setExpanded(true);
		std::vector<std::shared_ptr<AbstractAPOInfo>> outputDevices = DeviceAPOInfo::loadAllInfos(false);
		addDevices(outputDevices, outputNode);

		QTreeWidgetItem* inputNode = new QTreeWidgetItem(ui.deviceTreeWidget, QStringList(tr("Capture devices")));
		inputNode->setExpanded(true);
		inputNode->setData(0, DeviceListDelegate::InputSideRole, true);
		std::vector<std::shared_ptr<AbstractAPOInfo>> inputDevices = DeviceAPOInfo::loadAllInfos(true);
		addDevices(inputDevices, inputNode);
	}
	catch (const RegistryError& e)
	{
		QMessageBox::critical(this, tr("Error while accessing the registry"), QString::fromStdWString(e.getMessage()));
	}

	// Every install mode is offered: the minimum supported Windows is 10 1809,
	// the oldest Qt 6.10 runs on, and SFX/MFX/EFX exist from Windows 8.1 on.

	finishSetup();

	const auto verification = ApoRegistration::verify(systemRegistry(), true);
	switch (ApoRegistration::repairNotice(verification))
	{
	case ApoRegistration::RepairNotice::Repaired:
		QMessageBox::information(this, tr("Info"), tr("A registry value that is required for the operation of Equalizer APO was not set correctly. "
			"This might have been caused by a driver installation or uninstallation. The value has been corrected. A reboot may be required so that the changes can take effect."));
		askForReboot = true;
		break;
	case ApoRegistration::RepairNotice::Failed:
		QMessageBox::warning(this, tr("Error while accessing the registry"),
			tr("The registry repair did not finish. Reinstall Equalizer APO or see DeviceSelector.log for details."));
		break;
	case ApoRegistration::RepairNotice::None:
		break;
	}
}

DeviceSelector::DeviceSelector(const std::vector<std::shared_ptr<AbstractAPOInfo>>& playback,
	const std::vector<std::shared_ptr<AbstractAPOInfo>>& capture, QWidget* parent)
	: QDialog(parent)
{
	setupChrome();

	QTreeWidgetItem* outputNode = new QTreeWidgetItem(ui.deviceTreeWidget, QStringList(tr("Playback devices")));
	outputNode->setExpanded(true);
	addDevices(playback, outputNode);

	QTreeWidgetItem* inputNode = new QTreeWidgetItem(ui.deviceTreeWidget, QStringList(tr("Capture devices")));
	inputNode->setExpanded(true);
	inputNode->setData(0, DeviceListDelegate::InputSideRole, true);
	addDevices(capture, inputNode);

	finishSetup();
}

void DeviceSelector::setupChrome()
{
	ui.setupUi(this);
	// Bind the three labelled .ui rows to their values, not enum ordinals
	// (audit #467 TD-50).
	ui.installModeComboBox->setItemData(0, static_cast<int>(DeviceAPOInfo::INSTALL_LFX_GFX));
	ui.installModeComboBox->setItemData(1, static_cast<int>(DeviceAPOInfo::INSTALL_SFX_MFX));
	ui.installModeComboBox->setItemData(2, static_cast<int>(DeviceAPOInfo::INSTALL_SFX_EFX));

	setWindowFlags(windowFlags().setFlag(Qt::WindowContextHelpButtonHint, false));

	// Audit #250 F019: one display-version rule for all binaries (version.h).
	QString version = QString::fromStdWString(eapoDisplayVersionW());
	setWindowTitle(QString("Equalizer APO %0 Device Selector").arg(version));

	// The device list renders through the active skin's painter; the tree
	// keeps the data and behaviour. No native decorations or header - the
	// painted rows carry the whole presentation.
	ui.deviceTreeWidget->setItemDelegate(new DeviceListDelegate(ui.deviceTreeWidget));
	ui.deviceTreeWidget->setRootIsDecorated(false);
	// No indentation: every skin draws its own left-edge structure (bus
	// rails, gutters, port lanes), and a branch strip would sit outside the
	// delegate rect where the view fills palette Highlight on selection,
	// producing a detached selection bar.
	ui.deviceTreeWidget->setIndentation(0);
	// Sections fold on a single click (the delegate consumes the press) and
	// the delegate also folds on the double-click's second press; leave the
	// view's own double-click expansion off so the two never fight and every
	// rapid click toggles exactly once.
	ui.deviceTreeWidget->setExpandsOnDoubleClick(false);
	QPalette listPalette = ui.deviceTreeWidget->palette();
	listPalette.setBrush(QPalette::Highlight, Qt::transparent);
	ui.deviceTreeWidget->setPalette(listPalette);
	ui.deviceTreeWidget->setContextMenuPolicy(Qt::CustomContextMenu);

	// Skin-painted dialog buttons; the box only supplies the roles. The
	// title string reuses the .ui's original translation context.
	okButton = new SkinButton(tr("OK"), true, this);
	cancelButton = new SkinButton(tr("Cancel"), false, this);
	ui.buttonBox->addButton(okButton, QDialogButtonBox::AcceptRole);
	ui.buttonBox->addButton(cancelButton, QDialogButtonBox::RejectRole);
	ui.troubleshootingHeader->setTitle(QCoreApplication::translate("DeviceSelectorClass",
		"Troubleshooting options (only use in case of problems)"));

	// The stack only shows options for the one selected device. The silence
	// option applies to every device, so it sits below the stack and stays
	// visible whatever is selected; both fold together under the header.
	troubleshootingPanel = new QWidget(this);
	QVBoxLayout* panelLayout = new QVBoxLayout(troubleshootingPanel);
	panelLayout->setContentsMargins(0, 0, 0, 0);
	panelLayout->setSpacing(0);
	const int stackIndex = ui.troubleshootingLayout->indexOf(ui.stackedWidget);
	ui.troubleshootingLayout->removeWidget(ui.stackedWidget);
	panelLayout->addWidget(ui.stackedWidget);
	QWidget* allDevicesRow = new QWidget(troubleshootingPanel);
	QHBoxLayout* allDevicesLayout = new QHBoxLayout(allDevicesRow);
	// The style's own layout margins, as page_2's grid has, so the checkbox
	// lines up with the per-device options above it.
	int left = 0, top = 0, right = 0, bottom = 0;
	ui.gridLayout_3->getContentsMargins(&left, &top, &right, &bottom);
	allDevicesLayout->setContentsMargins(left, 0, right, bottom);
	ignoreConvolutionSilenceCheckBox = new QCheckBox(tr("Ignore silence in convolution"), allDevicesRow);
	ignoreConvolutionSilenceCheckBox->setObjectName(QStringLiteral("ignoreConvolutionSilenceCheckBox"));
	ignoreConvolutionSilenceCheckBox->setToolTip(tr("Cuts the silent end off impulse responses that Convolution and "
		"MultiConvolution load. A long silent tail costs as much processing as sound does and can cause dropouts. "
		"Applies to every device."));
	ignoreConvolutionSilenceCheckBox->setChecked(ignoreConvolutionSilenceStored);
	allDevicesLayout->addWidget(ignoreConvolutionSilenceCheckBox);
	parallelConvolutionCheckBox = new QCheckBox(tr("Multi-core convolution processing"), allDevicesRow);
	parallelConvolutionCheckBox->setObjectName(QStringLiteral("parallelConvolutionCheckBox"));
	parallelConvolutionCheckBox->setToolTip(tr("Spreads the work of Convolution and MultiConvolution over several "
		"CPU cores, so long impulse responses on many channels no longer load a single core. The sound and the "
		"latency stay the same.\n\nIt is optional because it starts extra audio threads. Turn it off if it causes "
		"dropouts on your system. Applies to every device."));
	parallelConvolutionCheckBox->setChecked(parallelConvolutionStored);
	allDevicesLayout->addWidget(parallelConvolutionCheckBox);
	allDevicesLayout->addStretch(1);
	panelLayout->addWidget(allDevicesRow);
	ui.troubleshootingLayout->insertWidget(stackIndex, troubleshootingPanel);

	// The resampler belongs to the receiving endpoint and only matters while it
	// receives, so it is Send's detail: it unfolds to the right of "Send" while
	// Send is ticked and is hidden otherwise (see updateButtons).
	resampleReceivedCheckBox = new QCheckBox(tr("Resample received audio"), ui.page_2);
	resampleReceivedCheckBox->setObjectName(QStringLiteral("resampleReceivedCheckBox"));
	resampleReceivedCheckBox->setToolTip(tr("Converts audio that Send: lines in other endpoints' configurations hand to "
		"this endpoint when their sample rate differs from this endpoint's, and keeps the two clocks aligned. Without it, "
		"a sender at another sample rate is refused. At equal sample rates nothing changes.\n\n"
		"It is optional because while it converts it uses CPU and a little latency, and the result is no longer "
		"bit-identical to what was sent."));
	ui.gridLayout_3->addWidget(ui.receiveCheckBox, 4, 1, 1, 1);
	ui.gridLayout_3->addWidget(resampleReceivedCheckBox, 4, 2, 1, 3);
	resampleReceivedCheckBox->setVisible(false);

	// Last, after the window flags and the title: the skin's caption in place
	// of the native one, as on the Editor's dialogs.
	DeviceCaption::mount(this);
}

void DeviceSelector::finishSetup()
{
	// Connected only after the devices are in place: itemChanged fires for
	// every setData during population, and updateList would dereference the
	// not-yet-stored device info.
	connect(ui.deviceTreeWidget, &QTreeWidget::itemChanged, this, &DeviceSelector::onDeviceToggled);
	connect(ui.deviceTreeWidget, &QTreeWidget::itemSelectionChanged, this, &DeviceSelector::onDeviceSelectionChanged);
	connect(ui.deviceTreeWidget, &QTreeWidget::customContextMenuRequested, this, &DeviceSelector::onDeviceContextMenuRequested);
	connect(ui.buttonBox, &QDialogButtonBox::accepted, this, &QDialog::accept);
	connect(ui.buttonBox, &QDialogButtonBox::rejected, this, &QDialog::reject);
	connect(this, &QDialog::accepted, this, &DeviceSelector::onDialogAccepted);
	connect(this, &QDialog::rejected, this, &DeviceSelector::onDialogRejected);
	connect(ui.copyDeviceCommandAction, &QAction::triggered, this, &DeviceSelector::onCopyDeviceCommandClicked);
	connect(ui.troubleshootingHeader, &DisclosureHeader::toggled, this, &DeviceSelector::onTroubleShootingToggled);
	connect(ui.installPreMixCheckBox, &QCheckBox::clicked, this, &DeviceSelector::onTroubleShootingOptionChanged);
	connect(ui.installPostMixCheckBox, &QCheckBox::clicked, this, &DeviceSelector::onTroubleShootingOptionChanged);
	connect(ui.useOriginalAPOPreMixCheckBox, &QCheckBox::clicked, this, &DeviceSelector::onTroubleShootingOptionChanged);
	connect(ui.useOriginalAPOPostMixCheckBox, &QCheckBox::clicked, this, &DeviceSelector::onTroubleShootingOptionChanged);
	connect(ui.installModeComboBox, QOverload<int>::of(&QComboBox::activated), this, &DeviceSelector::onTroubleShootingOptionChanged);
	connect(ui.allowSilentBufferCheckBox, &QCheckBox::clicked, this, &DeviceSelector::onTroubleShootingOptionChanged);
	connect(ui.asioEntryCheckBox, &QCheckBox::clicked, this, &DeviceSelector::onTroubleShootingOptionChanged);
	connect(ui.receiveCheckBox, &QCheckBox::clicked, this, &DeviceSelector::onTroubleShootingOptionChanged);
	connect(resampleReceivedCheckBox, &QCheckBox::clicked, this, &DeviceSelector::onTroubleShootingOptionChanged);
	connect(ui.autoCheckBox, &QCheckBox::clicked, this, &DeviceSelector::onTroubleShootingOptionChanged);
	connect(ui.asioSyncCheckBox, &QCheckBox::clicked, this, &DeviceSelector::onTroubleShootingOptionChanged);
	connect(ui.asioDeadlineComboBox, QOverload<int>::of(&QComboBox::activated), this, &DeviceSelector::onTroubleShootingOptionChanged);
	connect(ui.asioAutoStartCheckBox, &QCheckBox::clicked, this, &DeviceSelector::onTroubleShootingOptionChanged);
	connect(ui.asioHost32CheckBox, &QCheckBox::clicked, this, &DeviceSelector::onTroubleShootingOptionChanged);
	connect(ui.asioFloat64CheckBox, &QCheckBox::clicked, this, &DeviceSelector::onTroubleShootingOptionChanged);
	connect(ui.asioResampleCheckBox, &QCheckBox::clicked, this, &DeviceSelector::onTroubleShootingOptionChanged);
	connect(ui.asioInputsComboBox, QOverload<int>::of(&QComboBox::activated), this, &DeviceSelector::onTroubleShootingOptionChanged);
	connect(ignoreConvolutionSilenceCheckBox, &QCheckBox::clicked, this, &DeviceSelector::updateButtons);
	connect(parallelConvolutionCheckBox, &QCheckBox::clicked, this, &DeviceSelector::updateButtons);

	updateButtons();

	// The disclosure starts folded; the header never fired a signal yet, so
	// hide the panel directly instead of replaying the slide.
	troubleshootingPanel->setVisible(false);
	adjustSize();

	// adjustSize() settles on the tree's minimum, which opens the dialog too
	// narrow to read the device names at a glance (reported after a clean
	// install, where nothing has been resized yet). Open at a size the list
	// reads comfortably at, as far as the screen allows.
	QSize wanted = size().expandedTo(QSize(760, 640));
	if (const QScreen* onScreen = screen())
		wanted = wanted.boundedTo(onScreen->availableGeometry().size() - QSize(40, 80));
	resize(wanted);

	deferScrollBarPolicy(ui.deviceTreeWidget);
}

void DeviceSelector::addDevices(const std::vector<std::shared_ptr<AbstractAPOInfo>>& devices, QTreeWidgetItem* parentNode)
{
	for (const std::shared_ptr<AbstractAPOInfo>& apoInfo : devices)
	{
		bool checked = false;
		if (apoInfo->isInstalled())
		{
			if (apoInfo->isBackingProductMissing())
				checked = false;
			else
				checked = true;
		}

		QTreeWidgetItem* item = new QTreeWidgetItem(parentNode,
			QStringList(QString::fromStdWString(apoInfo->getConnectionName())));
		// The info pointer first: everything downstream of itemChanged reads it.
		item->setData(0, Qt::UserRole, QVariant::fromValue(apoInfo));
		item->setData(0, DeviceListDelegate::DeviceNameRole, QString::fromStdWString(apoInfo->getDeviceName()));
		item->setData(0, DeviceListDelegate::StateTextRole, getStateText(apoInfo, checked));
		item->setData(0, DeviceListDelegate::InstalledRole, apoInfo->isInstalled());
		item->setData(0, DeviceListDelegate::DefaultDeviceRole, apoInfo->isDefaultDevice());
		item->setData(0, DeviceListDelegate::UnavailableRole, apoInfo->isDisabled() || apoInfo->isUnplugged());
		item->setData(0, DeviceListDelegate::InputSideRole, apoInfo->isInput());

		item->setCheckState(0, checked ? Qt::Checked : Qt::Unchecked);
	}
}

void DeviceSelector::previewHoverDevice(int sectionRow, int deviceRow)
{
	QTreeWidgetItem* section = ui.deviceTreeWidget->topLevelItem(sectionRow);
	DeviceListDelegate* delegate = qobject_cast<DeviceListDelegate*>(ui.deviceTreeWidget->itemDelegate());
	if (section == nullptr || delegate == nullptr || deviceRow >= section->childCount())
		return;
	delegate->setForcedHover(ui.deviceTreeWidget->indexFromItem(section->child(deviceRow)));
}

void DeviceSelector::previewSelectDevice(int sectionRow, int deviceRow)
{
	QTreeWidgetItem* section = ui.deviceTreeWidget->topLevelItem(sectionRow);
	if (section == nullptr || deviceRow >= section->childCount())
		return;
	ui.deviceTreeWidget->setCurrentItem(section->child(deviceRow));
}

void DeviceSelector::previewCheckDevice(int sectionRow, int deviceRow)
{
	QTreeWidgetItem* section = ui.deviceTreeWidget->topLevelItem(sectionRow);
	if (section == nullptr || deviceRow >= section->childCount())
		return;
	section->child(deviceRow)->setCheckState(0, Qt::Checked);
}

void DeviceSelector::previewRemoveBuffer()
{
	// The preview roster has no wrapper record behind its ASIO rows, so a
	// click would be undone by the selection refresh that follows it. Pin
	// the view state the way a real record's click leaves it.
	ui.asioSyncCheckBox->setChecked(true);
	showAsioWaitTime(true);
}

void DeviceSelector::previewAsioEntry()
{
	// The preview roster's endpoints carry no install state, so pin what a
	// real endpoint shows once "Use in ASIO apps" is ticked: the entry's
	// options unfolded under it.
	ui.asioEntryCheckBox->setChecked(true);
	placeAsioOptions(true);
	ui.asioOptionsBox->setVisible(true);
	for (QWidget* control : {static_cast<QWidget*>(ui.asioSyncCheckBox), static_cast<QWidget*>(ui.asioAutoStartCheckBox),
		static_cast<QWidget*>(ui.asioHost32CheckBox), static_cast<QWidget*>(ui.asioFloat64CheckBox),
		static_cast<QWidget*>(ui.asioResampleCheckBox)})
		control->setEnabled(true);
	// The preview's selected endpoint plays, so its entry offers the inputs
	// row, with nothing picked yet.
	ui.asioInputsBox->setVisible(true);
	ui.asioInputsLabel->setEnabled(true);
	ui.asioInputsComboBox->setEnabled(true);
	fillAsioInputs(std::wstring());
}

void DeviceSelector::previewAsioInputs()
{
	// After previewAsioEntry: the entry with a recording endpoint picked as
	// its inputs, the first one the roster lists.
	ui.asioInputsComboBox->setCurrentIndex(ui.asioInputsComboBox->count() > 1 ? 1 : 0);
}

// The recording endpoints a playback entry can take its inputs from (#575):
// every capture endpoint in the list, named as Windows names them
// ("Microphone (UMIK-2)"). Only Windows endpoints can be opened in
// exclusive mode, so ASIO drivers (their own entries have inputs) and
// Voicemeeter rows are left out; the preview kinds stand in for endpoints in
// the gallery. A recorded choice that is no longer listed stays selected,
// so opening the dialog never drops it.
void DeviceSelector::fillAsioInputs(const std::wstring& selected)
{
	const QSignalBlocker blocker(ui.asioInputsComboBox);
	ui.asioInputsComboBox->clear();
	ui.asioInputsComboBox->addItem(tr("None (playback only)"), QString());
	for (int index = 0; index < ui.deviceTreeWidget->topLevelItemCount(); index++)
	{
		const QTreeWidgetItem* topItem = ui.deviceTreeWidget->topLevelItem(index);
		for (int i = 0; i < topItem->childCount(); i++)
		{
			const std::shared_ptr<AbstractAPOInfo> apoInfo = topItem->child(i)->data(0, Qt::UserRole).value<std::shared_ptr<AbstractAPOInfo>>();
			if (apoInfo == nullptr || !apoInfo->isInput())
				continue;
			const AbstractAPOInfo::Kind kind = apoInfo->kind();
			if (kind != AbstractAPOInfo::Kind::Endpoint && kind != AbstractAPOInfo::Kind::Preview
				&& kind != AbstractAPOInfo::Kind::Gallery)
				continue;
			ui.asioInputsComboBox->addItem(QStringLiteral("%1 (%2)").arg(QString::fromStdWString(apoInfo->getConnectionName()),
				QString::fromStdWString(apoInfo->getDeviceName())), QString::fromStdWString(apoInfo->getDeviceGuid()));
		}
	}
	const QString wanted = QString::fromStdWString(selected);
	int current = ui.asioInputsComboBox->findData(wanted);
	if (current < 0)
	{
		ui.asioInputsComboBox->addItem(tr("A recording device that is not connected"), wanted);
		current = ui.asioInputsComboBox->count() - 1;
	}
	ui.asioInputsComboBox->setCurrentIndex(current);
}

void DeviceSelector::previewReceive()
{
	// The preview roster's endpoints carry no install state, so pin what a
	// real endpoint shows once "Send" is ticked: the resampling option
	// unfolded beside it.
	ui.receiveCheckBox->setEnabled(true);
	ui.receiveCheckBox->setChecked(true);
	resampleReceivedCheckBox->setVisible(true);
}

void DeviceSelector::showAsioWaitTime(bool shown)
{
	ui.asioWaitLabel->setVisible(shown);
	ui.asioDeadlineComboBox->setVisible(shown);
}

void DeviceSelector::placeAsioOptions(bool underAsioEntry)
{
	// One set of controls serves an ASIO driver's page and an endpoint's
	// ASIO entry, so the wording, the handlers and the skins' styling are the
	// same in both places. Under the endpoint's checkbox the box is indented
	// to the checkbox text, which marks the options as that entry's details.
	QWidget* box = ui.asioOptionsBox;
	int indent = 0;
	if (underAsioEntry)
	{
		if (box->parentWidget() != ui.page_2)
			ui.gridLayout_3->addWidget(box, 3, 1, 1, 5);
		QStyleOptionButton option;
		option.initFrom(ui.asioEntryCheckBox);
		option.text = ui.asioEntryCheckBox->text();
		indent = ui.asioEntryCheckBox->style()->subElementRect(QStyle::SE_CheckBoxContents, &option, ui.asioEntryCheckBox).left();
	}
	else if (box->parentWidget() != ui.asioPage)
	{
		ui.asioLayout->insertWidget(0, box);
	}
	box->layout()->setContentsMargins(indent, 0, 0, 0);
}

bool DeviceSelector::readAsioOption(const QObject* sender, eapo::asio::EntryOptions& options) const
{
	if (sender == ui.asioSyncCheckBox)
		options.synchronous = ui.asioSyncCheckBox->isChecked();
	else if (sender == ui.asioDeadlineComboBox)
		options.deadlinePercent = deadlinePercentForIndex(ui.asioDeadlineComboBox->currentIndex());
	else if (sender == ui.asioAutoStartCheckBox)
		options.autoStart = ui.asioAutoStartCheckBox->isChecked();
	else if (sender == ui.asioHost32CheckBox)
		options.host32 = ui.asioHost32CheckBox->isChecked();
	else if (sender == ui.asioFloat64CheckBox)
		options.float64Samples = ui.asioFloat64CheckBox->isChecked();
	else if (sender == ui.asioResampleCheckBox)
		options.allowResampling = ui.asioResampleCheckBox->isChecked();
	else
		return false;
	return true;
}

void DeviceSelector::previewOpenTroubleshooting()
{
	ui.troubleshootingHeader->setChecked(true);
	// Skip the slide for deterministic shots: pin the panel at full height.
	if (troubleshootingSlide != nullptr)
		troubleshootingSlide->stop();
	troubleshootingPanel->setVisible(true);
	troubleshootingPanel->setMaximumHeight(QWIDGETSIZE_MAX);
}

void DeviceSelector::onDeviceSelectionChanged()
{
	updateButtons();
}

void DeviceSelector::onDeviceToggled(QTreeWidgetItem* item)
{
	updateList(item);
	updateButtons();
}

void DeviceSelector::onDeviceContextMenuRequested(const QPoint& pos)
{
	QMenu menu(this);
	menu.addAction(ui.copyDeviceCommandAction);
	menu.exec(ui.deviceTreeWidget->mapToGlobal(pos));
}

void DeviceSelector::onDialogAccepted()
{
	// The engine watches APP_REGPATH and reloads its configuration when the
	// value changes, so no audio restart is needed for this one.
	if (ignoreConvolutionSilenceCheckBox->isChecked() != ignoreConvolutionSilenceStored)
	{
		try
		{
			systemRegistry().writeValue(APP_REGPATH, ignoreConvolutionSilenceValueName,
				ignoreConvolutionSilenceCheckBox->isChecked() ? L"true" : L"false");
		}
		catch (const RegistryError& e)
		{
			QMessageBox::critical(this, tr("Error while accessing the registry"), QString::fromStdWString(e.getMessage()));
		}
	}

	if (parallelConvolutionCheckBox->isChecked() != parallelConvolutionStored)
	{
		try
		{
			systemRegistry().writeValue(APP_REGPATH, parallelConvolutionValueName,
				parallelConvolutionCheckBox->isChecked() ? L"true" : L"false");
		}
		catch (const RegistryError& e)
		{
			QMessageBox::critical(this, tr("Error while accessing the registry"), QString::fromStdWString(e.getMessage()));
		}
	}

	auto applied = DeviceChange::apply({}, DeviceChange::Context::Dialog);

	for (int index = 0; index < ui.deviceTreeWidget->topLevelItemCount(); index++)
	{
		QTreeWidgetItem* topItem = ui.deviceTreeWidget->topLevelItem(index);
		for (int i = 0; i < topItem->childCount(); i++)
		{
			QTreeWidgetItem* item = topItem->child(i);
			std::shared_ptr<AbstractAPOInfo> info = item->data(0, Qt::UserRole).value<std::shared_ptr<AbstractAPOInfo>>();
			bool checked = item->checkState(0) == Qt::Checked;

			// The operation put the endpoint back before throwing, and its
			// report is already in DeviceSelector.log. The installation
			// check that follows names the device and says what to do
			// (issue #502); the one case it has to tell apart is an endpoint
			// that was *not* put back, which the user has to know about
			// before they try again.
			const DevicePlan plan = planFor(checked, deviceFactsOf(*info));
			auto reportFailure = [&](const std::wstring& error, const DeviceInstallReport& report) {
				DeviceTestDialog::InstallFailure failure;
				failure.guid = QString::fromStdWString(info->getDeviceGuid());
				failure.connection = QString::fromStdWString(info->getConnectionName());
				failure.device = QString::fromStdWString(info->getDeviceName());
				failure.input = info->isInput();
				failure.defaultDevice = info->isDefaultDevice();
				failure.message = QString::fromStdWString(error);
				failure.leftPartial = report.leftInconsistent();
				// An endpoint that was put back can be asked again from the
				// check's Reinstall button. The other kinds of entry start
				// helper programs after a change, which only this dialog does.
				if (!failure.leftPartial && info->kind() == AbstractAPOInfo::Kind::Endpoint)
				{
					failure.retry = [plan, info](DeviceTestDialog::InstallFailure& again) {
						const auto retried = DeviceChange::apply({ { plan, info.get() } }, DeviceChange::Context::Dialog);
						if (retried.devices.front().error.empty())
							return true;
						again.message = QString::fromStdWString(retried.devices.front().error);
						again.leftPartial = retried.devices.front().report.leftInconsistent();
						return false;
					};
				}
				installFailures.append(failure);
			};

			const auto result = DeviceChange::apply({ { plan, info.get() } }, DeviceChange::Context::Dialog);
			applied.restartAudio = applied.restartAudio || result.restartAudio;
			// Every adapter operation throws WideError only (AbstractAPOInfo.h).
			// apply captures it so one failure cannot end the elevated process
			// mid-install (audit #348 TD-06).
			if (!result.devices.front().error.empty())
				reportFailure(result.devices.front().error, result.devices.front().report);
			else if (plan.action == DeviceAction::Install)
			{
				// Stopping the check that follows stops this install: the
				// dialog takes the APO off again, and Reinstall puts it back.
				DeviceTestDialog::NewInstall change;
				change.guid = QString::fromStdWString(info->getDeviceGuid());
				change.connection = QString::fromStdWString(info->getConnectionName());
				change.device = QString::fromStdWString(info->getDeviceName());
				change.input = info->isInput();
				change.defaultDevice = info->isDefaultDevice();
				auto run = [info](DeviceAction action) {
					const auto outcome = DeviceChange::apply({ { DevicePlan{action}, info.get() } }, DeviceChange::Context::Dialog);
					return QString::fromStdWString(outcome.devices.front().error);
				};
				change.undo = [run]() {return run(DeviceAction::Uninstall);};
				change.redo = [run]() {return run(DeviceAction::Install);};
				newInstalls.append(change);
			}
		}
	}

	// Process inspection and launch errors use the same wide error contract.
	try
	{
		if (applied.startVoicemeeterClient)
			VoicemeeterAPOInfo::ensureVoicemeeterClientRunning();
	}
	catch (const WideError& e)
	{
		LogFStatic(L"Could not start the Voicemeeter client: %s", e.getMessage().c_str());
	}

	if (applied.startResidentHost)
		LogFStatic(L"%s", ResidentHostLauncher::ensureStarted().c_str());
	finish(applied.restartAudio);
}

void DeviceSelector::onDialogRejected()
{
	if (hasUpgrades())
	{
		if (QMessageBox::warning(this, tr("Upgrades available"), tr("The APO installation of some devices should be upgraded. Do you really want to cancel?"),
			QMessageBox::StandardButtons(QMessageBox::Yes | QMessageBox::No)) == QMessageBox::No)
			return;
	}

	finish(false);
}

void DeviceSelector::finish(bool deviceUpdated)
{
	int dialogResult = 0;
	const bool runCheck = QCoreApplication::instance()->arguments().contains("/i")
		|| deviceUpdated || askForReboot;
	// A change that was refused is reported even when nothing else changed
	// and there is nothing for the check to ask.
	if (runCheck || !installFailures.isEmpty())
	{
		DeviceTestDialog testDialog(installFailures, newInstalls, runCheck);
		dialogResult = testDialog.exec();
	}

	int returnCode = 0;
	if (QCoreApplication::instance()->arguments().contains("/i"))
	{
		QMessageBox::information(this, tr("Info"), tr("This dialog can be reopened anytime by launching Device Selector from the start menu."));
		if (dialogResult == -1)
			returnCode = 1;
	}
	else if (dialogResult == -1)
	{
		if (QMessageBox::question(this, tr("Reboot"), tr("To apply the changes, Windows should be rebooted. Reboot now?")) == QMessageBox::Yes)
		{
			winutil::UniqueHandle tokenHandle;
			if (OpenProcessToken(GetCurrentProcess(), TOKEN_ADJUST_PRIVILEGES | TOKEN_QUERY,
				tokenHandle.put()))
			{
				LUID luid;
				if (LookupPrivilegeValue(nullptr, SE_SHUTDOWN_NAME, &luid))
				{
					TOKEN_PRIVILEGES tp;
					tp.PrivilegeCount = 1;
					tp.Privileges[0].Luid = luid;
					tp.Privileges[0].Attributes = SE_PRIVILEGE_ENABLED;

					if (AdjustTokenPrivileges(tokenHandle.get(), FALSE, &tp,
						sizeof(TOKEN_PRIVILEGES), nullptr, nullptr))
						InitiateShutdownW(nullptr, nullptr, 0, SHUTDOWN_RESTART | SHUTDOWN_GRACE_OVERRIDE, SHTDN_REASON_MAJOR_APPLICATION | SHTDN_REASON_MINOR_MAINTENANCE);
				}
			}
		}
	}

	QCoreApplication::exit(returnCode);
}

void DeviceSelector::onCopyDeviceCommandClicked()
{
	QString command = "Device: ";

	QList<QTreeWidgetItem*> list = ui.deviceTreeWidget->selectedItems();

	bool first = true;
	for (QTreeWidgetItem* item : list)
	{
		if (item->childCount() != 0)
			continue;

		if (first)
			first = false;
		else
			command += "; ";

		std::shared_ptr<AbstractAPOInfo> info = item->data(0, Qt::UserRole).value<std::shared_ptr<AbstractAPOInfo>>();
		command += QString::fromStdWString(info->getDeviceString()).replace(';', ' ');
	}

	QClipboard* clipboard = QGuiApplication::clipboard();
	clipboard->setText(command);
}

void DeviceSelector::onTroubleShootingToggled(bool on)
{
	// Disclosure slide: the panel's maximumHeight sweeps between 0 and its
	// natural height. 160ms OutCubic reads as a fold without ever feeling
	// like waiting; the indicator is restyled as a fold chevron in
	// main.cpp's theme sheet.
	if (troubleshootingSlide == nullptr)
	{
		troubleshootingSlide = new QPropertyAnimation(troubleshootingPanel, "maximumHeight", this);
		troubleshootingSlide->setEasingCurve(QEasingCurve::OutCubic);
		connect(troubleshootingSlide, &QPropertyAnimation::finished, this, [this]() {
			if (!ui.troubleshootingHeader->isChecked())
				troubleshootingPanel->setVisible(false);
			// Release the clamp so future layout changes (translations, DPI)
			// keep sizing the open panel naturally.
			troubleshootingPanel->setMaximumHeight(QWIDGETSIZE_MAX);
		});
	}

	troubleshootingSlide->stop();
	troubleshootingSlide->setDuration(MotionPreference::duration(160));
	if (on)
	{
		troubleshootingPanel->setMaximumHeight(0);
		troubleshootingPanel->setVisible(true);
		troubleshootingSlide->setStartValue(0);
		troubleshootingSlide->setEndValue(troubleshootingPanel->sizeHint().height());
	}
	else
	{
		troubleshootingSlide->setStartValue(troubleshootingPanel->height());
		troubleshootingSlide->setEndValue(0);
	}
	troubleshootingSlide->start();
}

void DeviceSelector::onTroubleShootingOptionChanged()
{
	QList<QTreeWidgetItem*> list = ui.deviceTreeWidget->selectedItems();
	for (QTreeWidgetItem* item : list)
	{
		if (item->childCount() != 0)
			continue;

		std::shared_ptr<AbstractAPOInfo> info = item->data(0, Qt::UserRole).value<std::shared_ptr<AbstractAPOInfo>>();
		DeviceAPOInfo* deviceInfo = dynamic_cast<DeviceAPOInfo*>(info.get());
		if (deviceInfo != nullptr)
		{
			const QObject* sender = QObject::sender();
			if (sender == ui.installPreMixCheckBox)
				deviceInfo->getSelectedInstallState().installPreMix = ui.installPreMixCheckBox->isChecked();
			else if (sender == ui.installPostMixCheckBox)
			{
				DeviceAPOInfo::InstallState& state = deviceInfo->getSelectedInstallState();
				state.installPostMix = ui.installPostMixCheckBox->isChecked();
				// Receiving runs in the post-mix APO; without it there is
				// nothing to keep running.
				if (!state.installPostMix)
					state.receiveFromEndpoints = false;
			}
			else if (sender == ui.useOriginalAPOPreMixCheckBox)
				deviceInfo->getSelectedInstallState().useOriginalAPOPreMix = ui.useOriginalAPOPreMixCheckBox->isChecked();
			else if (sender == ui.useOriginalAPOPostMixCheckBox)
				deviceInfo->getSelectedInstallState().useOriginalAPOPostMix = ui.useOriginalAPOPostMixCheckBox->isChecked();
			else if (sender == ui.installModeComboBox)
				deviceInfo->getSelectedInstallState().installMode = static_cast<DeviceAPOInfo::InstallMode>(ui.installModeComboBox->currentData().toInt());
			else if (sender == ui.allowSilentBufferCheckBox)
				deviceInfo->getSelectedInstallState().allowSilentBufferModification = ui.allowSilentBufferCheckBox->isChecked();
			else if (sender == ui.autoCheckBox)
				deviceInfo->getSelectedInstallState().autoAdjust = ui.autoCheckBox->isChecked();
			else if (sender == ui.receiveCheckBox)
			{
				// The keepalive stream's input is silence, and without
				// silent buffer modification the APO discards its output on
				// silent input, so receiving turns that option on with it.
				DeviceAPOInfo::InstallState& state = deviceInfo->getSelectedInstallState();
				state.receiveFromEndpoints = ui.receiveCheckBox->isChecked();
				if (state.receiveFromEndpoints)
					state.allowSilentBufferModification = true;
			}
			else if (sender == resampleReceivedCheckBox)
				deviceInfo->getSelectedInstallState().resampleReceived = resampleReceivedCheckBox->isChecked();
			else if (sender == ui.asioEntryCheckBox)
			{
				DeviceAPOInfo::InstallState& state = deviceInfo->getSelectedInstallState();
				state.asioEntry = ui.asioEntryCheckBox->isChecked();
				// Folding the entry away drops what was picked under it, so an
				// entry ticked, edited and unticked again is no pending change.
				if (!state.asioEntry)
				{
					state.asioEntryOptions = deviceInfo->getCurrentInstallState().asioEntryOptions;
					state.asioInputsFrom = deviceInfo->getCurrentInstallState().asioInputsFrom;
				}
			}
			else if (sender == ui.asioInputsComboBox)
			{
				deviceInfo->getSelectedInstallState().asioInputsFrom = ui.asioInputsComboBox->currentData().toString().toStdWString();
			}
			else
			{
				readAsioOption(sender, deviceInfo->getSelectedInstallState().asioEntryOptions);
			}
		}
		AsioAPOInfo* asioInfo = dynamic_cast<AsioAPOInfo*>(info.get());
		if (asioInfo != nullptr)
		{
			eapo::asio::EntryOptions options = asioInfo->getEntryOptions();
			if (readAsioOption(QObject::sender(), options))
				asioInfo->setEntryOptions(options);
		}
		// The wait time is the buffer removal's own detail: it unfolds beside
		// the checkbox while the buffer is removed and is gone otherwise.
		showAsioWaitTime(ui.asioSyncCheckBox->isEnabled() && ui.asioSyncCheckBox->isChecked());

		updateList(item);
	}

	updateButtons();
}

void DeviceSelector::updateList(QTreeWidgetItem* item)
{
	std::shared_ptr<AbstractAPOInfo> apoInfo = item->data(0, Qt::UserRole).value<std::shared_ptr<AbstractAPOInfo>>();
	bool checked = item->checkState(0) == Qt::Checked;

	item->setData(0, DeviceListDelegate::StateTextRole, getStateText(apoInfo, checked));
}

void DeviceSelector::updateButtons()
{
	bool changed = isChanged();
	if (changed || !isAnySelected())
	{
		okButton->setVisible(true);
		okButton->setEnabled(changed);
		cancelButton->setText(tr("Cancel"));
	}
	else
	{
		okButton->setVisible(false);
		cancelButton->setText(tr("Close"));
	}

	QList<QTreeWidgetItem*> list = ui.deviceTreeWidget->selectedItems();
	bool noGroupsSelected = !list.isEmpty();
	for (QTreeWidgetItem* item : list)
	{
		if (item->childCount() != 0)
		{
			noGroupsSelected = false;
			break;
		}
	}

	ui.copyDeviceCommandAction->setEnabled(noGroupsSelected);

	bool enable = false;
	bool isInput = false;
	bool hasOriginalAPOPreMix = true;
	bool hasOriginalAPOPostMix = true;
	bool asioSelected = false;
	eapo::asio::EntryOptions asioOptions;
	bool asioCanHost32 = true;   // the preview roster has the 32-bit wrapper
	DeviceAPOInfo::InstallState installState;
	if (noGroupsSelected && list.size() == 1)
	{
		QTreeWidgetItem* item = list[0];
		enable = item->checkState(0) == Qt::Checked;

		std::shared_ptr<AbstractAPOInfo> apoInfo = item->data(0, Qt::UserRole).value<std::shared_ptr<AbstractAPOInfo>>();
		DeviceAPOInfo* deviceApoInfo = dynamic_cast<DeviceAPOInfo*>(apoInfo.get());
		if (deviceApoInfo != nullptr)
		{
			isInput = deviceApoInfo->isInput();
			hasOriginalAPOPreMix = deviceApoInfo->getOriginalAPOPreMix() != L"";
			hasOriginalAPOPostMix = deviceApoInfo->getOriginalAPOPostMix() != L"";
			installState = deviceApoInfo->getSelectedInstallState();
			asioOptions = installState.asioEntryOptions;
			asioCanHost32 = deviceApoInfo->canHostAsio32();
		}
		// Keyed on the device kind, not the class, so the preview roster
		// (plain preview records marked ASIO) shows the page in the gallery.
		asioSelected = apoInfo->kind() == AbstractAPOInfo::Kind::Asio;
		const AsioAPOInfo* asioInfo = dynamic_cast<const AsioAPOInfo*>(apoInfo.get());
		if (asioInfo != nullptr)
		{
			asioOptions = asioInfo->getEntryOptions();
			asioCanHost32 = asioInfo->canHost32();
		}
	}

	ui.preMixLabel->setEnabled(enable);
	ui.postMixLabel->setEnabled(enable && !isInput);
	ui.installPreMixCheckBox->setEnabled(enable);
	ui.installPostMixCheckBox->setEnabled(enable && !isInput);
	ui.useOriginalAPOPreMixCheckBox->setEnabled(enable && hasOriginalAPOPreMix && installState.installPreMix);
	ui.useOriginalAPOPostMixCheckBox->setEnabled(enable && !isInput && hasOriginalAPOPostMix && installState.installPostMix);
	ui.installModeComboBox->setEnabled(enable);
	// While the endpoint receives, silent buffer modification is required
	// and shown on without being editable.
	ui.allowSilentBufferCheckBox->setEnabled(enable && !installState.receiveFromEndpoints);
	ui.asioEntryCheckBox->setEnabled(enable);
	// Receiving happens in the post-mix APO of a playback endpoint.
	ui.receiveCheckBox->setEnabled(enable && !isInput && installState.installPostMix);
	// Send's detail: shown only while Send is ticked. Its value is kept while
	// receiving is off; it only has an effect while receiving.
	resampleReceivedCheckBox->setVisible(enable && !isInput && installState.installPostMix
		&& installState.receiveFromEndpoints);
	// Page 0: nothing to say. Page 1: an endpoint's APO chain. Page 2: an
	// ASIO target's options.
	ui.stackedWidget->setCurrentIndex(!enable ? 0 : (asioSelected ? 2 : 1));
	// The ASIO options belong to the ASIO target's page, or to an endpoint's
	// "Use in ASIO apps", under which they unfold while the entry is ticked.
	const bool underAsioEntry = enable && !asioSelected;
	placeAsioOptions(underAsioEntry);
	ui.asioOptionsBox->setVisible(!underAsioEntry || installState.asioEntry);
	const bool asioEnabled = enable && (asioSelected || installState.asioEntry);
	ui.asioSyncCheckBox->setEnabled(asioEnabled);
	ui.asioSyncCheckBox->setChecked(asioOptions.synchronous);
	ui.asioDeadlineComboBox->setCurrentIndex(deadlineIndexForPercent(asioOptions.deadlinePercent));
	showAsioWaitTime(asioEnabled && asioOptions.synchronous);
	ui.asioAutoStartCheckBox->setEnabled(asioEnabled);
	ui.asioAutoStartCheckBox->setChecked(asioOptions.autoStart);
	ui.asioHost32CheckBox->setEnabled(asioEnabled && asioCanHost32);
	ui.asioHost32CheckBox->setChecked(asioOptions.host32 && asioCanHost32);
	ui.asioFloat64CheckBox->setEnabled(asioEnabled);
	ui.asioFloat64CheckBox->setChecked(asioOptions.float64Samples);
	ui.asioResampleCheckBox->setEnabled(asioEnabled);
	ui.asioResampleCheckBox->setChecked(asioOptions.allowResampling);
	// A playback endpoint's entry can take its inputs from a recording
	// endpoint (#575). An ASIO driver has its own inputs and a recording
	// endpoint's entry is one, so the row belongs to playback entries only.
	const bool inputsOffered = underAsioEntry && installState.asioEntry && !isInput;
	ui.asioInputsBox->setVisible(inputsOffered);
	if (inputsOffered)
		fillAsioInputs(installState.asioInputsFrom);
	ui.asioInputsLabel->setEnabled(asioEnabled);
	ui.asioInputsComboBox->setEnabled(asioEnabled);

	ui.installPreMixCheckBox->setChecked(installState.installPreMix);
	ui.installPostMixCheckBox->setChecked(installState.installPostMix);
	ui.useOriginalAPOPreMixCheckBox->setChecked(installState.useOriginalAPOPreMix && hasOriginalAPOPreMix);
	ui.useOriginalAPOPostMixCheckBox->setChecked(installState.useOriginalAPOPostMix && hasOriginalAPOPostMix);

	ui.installModeComboBox->setCurrentIndex(ui.installModeComboBox->findData(static_cast<int>(installState.installMode)));

	ui.allowSilentBufferCheckBox->setChecked(installState.allowSilentBufferModification);
	ui.asioEntryCheckBox->setChecked(installState.asioEntry);
	ui.receiveCheckBox->setChecked(installState.receiveFromEndpoints && !isInput);
	resampleReceivedCheckBox->setChecked(installState.resampleReceived && !isInput);
	ui.autoCheckBox->setChecked(installState.autoAdjust);
}

bool DeviceSelector::isAnySelected()
{
	bool anySelected = false;

	for (int index = 0; index < ui.deviceTreeWidget->topLevelItemCount(); index++)
	{
		QTreeWidgetItem* topItem = ui.deviceTreeWidget->topLevelItem(index);
		for (int i = 0; i < topItem->childCount(); i++)
		{
			QTreeWidgetItem* item = topItem->child(i);
			if (item->checkState(0) == Qt::Checked)
			{
				anySelected = true;
				break;
			}
		}
	}

	return anySelected;
}

bool DeviceSelector::isChanged()
{
	bool changed = ignoreConvolutionSilenceCheckBox->isChecked() != ignoreConvolutionSilenceStored
		|| parallelConvolutionCheckBox->isChecked() != parallelConvolutionStored;

	for (int index = 0; index < ui.deviceTreeWidget->topLevelItemCount(); index++)
	{
		QTreeWidgetItem* topItem = ui.deviceTreeWidget->topLevelItem(index);
		for (int i = 0; i < topItem->childCount(); i++)
		{
			QTreeWidgetItem* item = topItem->child(i);
			std::shared_ptr<AbstractAPOInfo> apoInfo = item->data(0, Qt::UserRole).value<std::shared_ptr<AbstractAPOInfo>>();
			bool checked = item->checkState(0) == Qt::Checked;
			if (planFor(checked, deviceFactsOf(*apoInfo)).changesSomething())
			{
				changed = true;
				break;
			}
		}
	}

	return changed;
}

bool DeviceSelector::hasUpgrades()
{
	bool hasUpgrades = false;

	for (int index = 0; index < ui.deviceTreeWidget->topLevelItemCount(); index++)
	{
		QTreeWidgetItem* topItem = ui.deviceTreeWidget->topLevelItem(index);
		for (int i = 0; i < topItem->childCount(); i++)
		{
			QTreeWidgetItem* item = topItem->child(i);
			std::shared_ptr<AbstractAPOInfo> apoInfo = item->data(0, Qt::UserRole).value<std::shared_ptr<AbstractAPOInfo>>();
			bool checked = item->checkState(0) == Qt::Checked;
			if (planFor(checked, deviceFactsOf(*apoInfo)).isUpgrade())
			{
				hasUpgrades = true;
				break;
			}
		}
	}

	return hasUpgrades;
}

QString DeviceSelector::getStateText(const std::shared_ptr<AbstractAPOInfo>& apoInfo, bool checked)
{
	QString state;
	const DevicePlan plan = planFor(checked, deviceFactsOf(*apoInfo));
	switch (plan.action)
	{
	case DeviceAction::Install:
		state = tr("APO will be installed");
		break;
	case DeviceAction::Uninstall:
		state = tr("APO will be uninstalled");
		break;
	case DeviceAction::Reinstall:
		if (plan.reason == DevicePlan::Reason::Upgrade)
			state = tr("APO will be upgraded");
		else if (plan.reason == DevicePlan::Reason::Changes)
			state = tr("APO installation will be changed");
		else
			state = tr("Audio enhancements will be enabled");
		break;
	case DeviceAction::None:
		state = apoInfo->isInstalled() ? tr("APO is already installed") : tr("APO can be installed");
		break;
	}

	if (apoInfo->isBackingProductMissing())
		state += ", " + tr("Voicemeeter was uninstalled");
	else if (apoInfo->isDefaultDevice())
		state += ", " + tr("Default device");

	// The transport (ASIO) is the row's leading word already, the way an
	// endpoint's connection is; the state line does not say it again.

	if (apoInfo->isDisabled())
		state += ", " + tr("Disabled");
	if (apoInfo->isUnplugged())
		state += ", " + tr("Unplugged");

	return state;
}
