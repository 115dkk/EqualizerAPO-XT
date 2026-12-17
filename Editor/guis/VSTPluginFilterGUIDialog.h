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

#pragma once

#include <memory>

#include <QDialog>
#include <QCheckBox>
#include "vst/VSTPluginInstance.h"

namespace Ui {
class VSTPluginFilterGUIDialog;
}

class VSTPluginFilterGUIDialog : public QDialog
{
	Q_OBJECT

public:
	explicit VSTPluginFilterGUIDialog(QWidget* parent, VSTPluginInstance* effect, bool autoApply);
	~VSTPluginFilterGUIDialog();
	void forgetDetachedInstance();

	QPushButton* getApplyButton();
	QCheckBox* getAutoApplyCheckBox();
	// False when the plugin could not open its editor into the dialog (no
	// editor, no view, attach refused). The caller must not show the dialog
	// then: it would be an empty 400x300 frame (audit #348).
	bool isEditorOpen() const { return editorOpen; }

	void onSizeWindow(int w, int h);

protected:
	// Re-scales the plug-in when the dialog moves to a display with
	// another scale; the frame follows through onSizeWindow.
	bool event(QEvent* event) override;

private slots:
	void on_autoApplyCheckBox_clicked(bool checked);

private:
	std::unique_ptr<Ui::VSTPluginFilterGUIDialog> ui;
	// Non-owning: the dialog is stack-bound inside the effect owner's method.
	VSTPluginInstance* effect;
	bool editorOpen = false;
	// The device pixel ratio the plug-in was last laid out at.
	double editorScale = 1.0;
};
