/*
    This file is part of Equalizer APO, a system-wide equalizer.
    Copyright (C) 2017  Jonas Thedering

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

#include <QEvent>
#include <QPushButton>
#include "VSTPluginFilterGUIDialog.h"
#include "ui_VSTPluginFilterGUIDialog.h"
#include "Editor/helpers/VstPanelCall.h"

VSTPluginFilterGUIDialog::VSTPluginFilterGUIDialog(QWidget* parent, VSTPluginInstance* effect, bool autoApply)
	: QDialog(parent, Qt::WindowCloseButtonHint),
	ui(std::make_unique<Ui::VSTPluginFilterGUIDialog>()),
	effect(effect)
{
	ui->setupUi(this);
	ui->autoApplyCheckBox->setChecked(autoApply);

	std::wstring pluginName;
	pluginCallGuarded([&] { pluginName = effect->getName(); });
	QString name = QString::fromStdWString(pluginName);
	setWindowTitle(name);

	HWND hwnd = (HWND)ui->frame->winId();

	short width, height;

	// Size the plugin for the monitor the dialog opens on. The parent is already
	// shown, so its device pixel ratio is reliable; the dialog's own is not yet.
	double scaleFactor = (parent != nullptr) ? parent->devicePixelRatioF() : devicePixelRatioF();
	editorOpen = vstPanelCallGuarded([&]() {
		return effect->startEditing(hwnd, &width, &height, scaleFactor);
	});
	editorScale = scaleFactor;
	if (!editorOpen)
		return;

	ui->frame->setFixedSize(width, height);
	effect->setSizeWindowFunc([this](int width, int height) { onSizeWindow(width, height); });
}

void VSTPluginFilterGUIDialog::forgetDetachedInstance()
{
	editorOpen = false;
	effect = nullptr;
	if (isVisible())
		reject();
}

VSTPluginFilterGUIDialog::~VSTPluginFilterGUIDialog()
{
	if (effect == nullptr)
		return;
	// Unconditional: a VST3 startEditing that failed after creating its view
	// still needs it released before this dialog's frame goes away.
	pluginCallGuarded([&] { effect->stopEditing(); });
	effect->setSizeWindowFunc(nullptr);
}

QPushButton* VSTPluginFilterGUIDialog::getApplyButton()
{
	return ui->buttonBox->button(QDialogButtonBox::Apply);
}

QCheckBox* VSTPluginFilterGUIDialog::getAutoApplyCheckBox()
{
	return ui->autoApplyCheckBox;
}

bool VSTPluginFilterGUIDialog::event(QEvent* event)
{
	const bool handled = QDialog::event(event);
	if (event->type() == QEvent::DevicePixelRatioChange && editorOpen
		&& !qFuzzyCompare(devicePixelRatioF(), editorScale))
	{
		editorScale = devicePixelRatioF();
		vstPanelCallGuarded([&] { return effect->setEditorScale(editorScale); });
	}
	return handled;
}

void VSTPluginFilterGUIDialog::onSizeWindow(int w, int h)
{
	ui->frame->setFixedSize(w, h);
}

void VSTPluginFilterGUIDialog::on_autoApplyCheckBox_clicked(bool checked)
{
	if (checked)
		getApplyButton()->click();
}
