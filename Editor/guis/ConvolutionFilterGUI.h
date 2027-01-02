/*
    This file is part of EqualizerAPO, a system-wide equalizer.
    Copyright (C) 2015  Jonas Thedering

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

#include "Editor/IFilterGUI.h"
#include "Editor/widgets/cards/ReferenceProbeRequests.h"

namespace Ui {
class ConvolutionFilterGUI;
}

class ConvolutionFilterGUI : public IFilterGUI
{
	Q_OBJECT

public:
	explicit ConvolutionFilterGUI(const QString& configPath, unsigned deviceSampleRate, const QString& path);
	~ConvolutionFilterGUI();

	void store(QString& command, QString& parameters) override;

private slots:
	void on_selectFileToolButton_clicked();

	void on_pathLineEdit_editingFinished();

private:
	struct FileState
	{
		bool exists = false;
		bool readable = true;
		bool supported = false;
		int sampleRate = 0;
		qint64 frames = 0;
	};

	QString impulseResponsePath() const;
	void updateFileInfo();
	void showFileInfo();

	std::unique_ptr<Ui::ConvolutionFilterGUI> ui;
	QString configPath;
	unsigned deviceSampleRate;
	FileAnswer<FileState> fileState;
};
