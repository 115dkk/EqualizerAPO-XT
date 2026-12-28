/*
	This file is part of EqualizerAPO-XT, a system-wide equalizer.
	Ported from evoeram/equalizerAPO64, a fork of Equalizer APO.
	SPDX-FileCopyrightText: 2026 evoeram
	SPDX-FileCopyrightText: 2026 115dkk
	SPDX-License-Identifier: GPL-2.0-or-later
*/

#include <QDir>
#include <QFile>
#include <QFileDialog>
#include <QFileInfo>
#include <QGridLayout>
#include <QLabel>
#include <QPushButton>

#include "LiveprogFilterGUIDialog.h"
#include "LiveprogFilterGUI.h"
#include "helpers/GUIHelper.h"

using std::make_pair;
using std::pair;
using std::string;
using std::vector;

namespace
{
// The Editor reads the user-picked script itself (plain path, no policy
// involvement on this side) and hands the bytes to the shared parser.
bool readScript(const QString& absolutePath, string& utf8Bytes)
{
	QFile file(absolutePath);
	if (!file.open(QIODevice::ReadOnly))
		return false;
	utf8Bytes = file.readAll().toStdString();
	return true;
}
}

LiveprogFilterGUI::LiveprogFilterGUI(const QString& configPath, const QString& path,
	const vector<pair<std::wstring, double>>& parameterValues)
	: IFilterGUI(), configPath(configPath), pathText(path), parameterValues(parameterValues)
{
	auto* layout = new QGridLayout(this);
	layout->setContentsMargins(0, 0, 0, 0);

	layout->addWidget(new QLabel(tr("Script:"), this), 0, 0);

	nameLabel = new QLabel(this);
	nameLabel->setToolTip(tr("Path of the EEL (Liveprog) script"));
	layout->addWidget(nameLabel, 0, 1);

	descLabel = new QLabel(this);
	layout->addWidget(descLabel, 0, 2);

	paramsButton = new QPushButton(tr("Parameters..."), this);
	paramsButton->setToolTip(tr("Edit the parameters of the script"));
	connect(paramsButton, &QPushButton::clicked, this, &LiveprogFilterGUI::onParams);
	layout->addWidget(paramsButton, 0, 3);

	auto* browseButton = new QPushButton(tr("Browse..."), this);
	browseButton->setToolTip(tr("Select an EEL (Liveprog) script"));
	connect(browseButton, &QPushButton::clicked, this, &LiveprogFilterGUI::onBrowse);
	layout->addWidget(browseButton, 0, 4);

	layout->setColumnStretch(2, 1);

	{
		string utf8Bytes;
		if (readScript(absoluteScriptPath(), utf8Bytes))
			LiveprogScript::parse(absoluteScriptPath().toStdWString(), utf8Bytes, scriptInfo);
	}

	updateLabels();
}

LiveprogFilterGUI::~LiveprogFilterGUI() = default;

QString LiveprogFilterGUI::absoluteScriptPath() const
{
	QFileInfo fileInfo(configPath);
	QDir configDir = fileInfo.absoluteDir();
	if (pathText.length() > 0 && QDir::isRelativePath(pathText))
		fileInfo.setFile(configDir, pathText);
	else
		fileInfo.setFile(pathText);

	return fileInfo.absoluteFilePath();
}

double LiveprogFilterGUI::parameterValue(const std::wstring& key, double fallback) const
{
	for (const pair<std::wstring, double>& entry : parameterValues)
	{
		if (entry.first == key)
			return entry.second;
	}

	return fallback;
}

void LiveprogFilterGUI::updateLabels()
{
	// A script that did not parse keeps only its parameters-less shell: the
	// name row shows what went wrong and the parameter button stays off. An
	// empty reference means nothing was picked; a set reference that still
	// did not parse points at a missing or non-liveprog file, and showing it
	// makes the broken line visible instead of hiding it as "no script".
	if (pathText.isEmpty())
	{
		nameLabel->setText(tr("<no script selected>"));
		descLabel->setText(QString());
		descLabel->setToolTip(QString());
		nameLabel->setToolTip(QString());
		paramsButton->setEnabled(false);
	}
	else if (!scriptInfo.hasSampleSection)
	{
		nameLabel->setText(pathText);
		nameLabel->setToolTip(tr("This file could not be read as a liveprog script (missing, unreadable, or without an @sample section)"));
		descLabel->setText(QString());
		descLabel->setToolTip(QString());
		paramsButton->setEnabled(false);
	}
	else
	{
		QString name = QString::fromStdWString(scriptInfo.name);
		if (name.isEmpty())
			name = pathText;
		nameLabel->setText(name);
		nameLabel->setToolTip(absoluteScriptPath());
		QString description = QString::fromStdWString(scriptInfo.description);
		if (description == name || description == pathText)
			description = QString();
		descLabel->setText(description);
		descLabel->setToolTip(description);
		paramsButton->setEnabled(!scriptInfo.parameters.empty());
	}
}

void LiveprogFilterGUI::store(QString& command, QString& parameters)
{
	command = "Liveprog";

	// The script parameters are written for every parameter the script
	// declares, so a rewritten line carries its full meaning.
	QString path = pathText;
	if (path.contains(' '))
		path = "\"" + path + "\"";
	parameters = path;

	for (const LiveprogParameter& parameter : scriptInfo.parameters)
	{
		const double value = parameterValue(parameter.key, parameter.value);
		const QString valueText = parameter.isList
			? QString::number((qlonglong)value)
			: QString::number(value, 'g', 10);
		parameters += QString(" %0=%1").arg(QString::fromStdWString(parameter.key), valueText);
	}
}

void LiveprogFilterGUI::onBrowse()
{
	QFileInfo fileInfo(configPath);
	QDir configDir = fileInfo.absoluteDir();
	if (pathText.length() > 0)
		fileInfo.setFile(configDir, pathText);

	QFileDialog dialog(this, tr("Select EEL script"), fileInfo.absolutePath());
	dialog.setFileMode(QFileDialog::ExistingFile);
	dialog.setNameFilter(tr("EEL scripts (*.eel)"));
	if (pathText.length() > 0)
		dialog.selectFile(fileInfo.fileName());
	GUIHelper::prepareFileDialog(dialog);
	if (dialog.exec() != QDialog::Accepted)
		return;

	const QString absolutePath = dialog.selectedFiles().first();
	QString relativePath = configDir.relativeFilePath(absolutePath);
	if (relativePath.startsWith("../../"))
		relativePath = absolutePath;
	pathText = QDir::toNativeSeparators(relativePath);

	scriptInfo = LiveprogScriptInfo();
	{
		string utf8Bytes;
		if (readScript(absoluteScriptPath(), utf8Bytes))
			LiveprogScript::parse(absoluteScriptPath().toStdWString(), utf8Bytes, scriptInfo);
	}
	parameterValues.clear();
	for (const LiveprogParameter& parameter : scriptInfo.parameters)
		parameterValues.push_back(make_pair(parameter.key, parameter.value));

	updateLabels();
	emit updateModel();
}

void LiveprogFilterGUI::onParams()
{
	if (scriptInfo.parameters.empty())
		return;

	LiveprogFilterGUIDialog dialog(scriptInfo, parameterValues, this);
	if (dialog.exec() == QDialog::Accepted)
	{
		parameterValues = dialog.getValues();
		emit updateModel();
	}
}
