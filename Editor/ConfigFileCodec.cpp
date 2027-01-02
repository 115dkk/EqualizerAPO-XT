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

#include "ConfigFileCodec.h"
#include "engine/ConfigurationFileReader.h"

#ifdef Q_OS_WIN
#include "platform/windows/FileSharingRetry.h"
#include "platform/windows/Win32Error.h"
#else
#include <QFile>
#endif

QList<QString> ConfigFileCodec::decodeLines(const std::string& bytes)
{
	QList<QString> lines;
	for (const auto& line : ConfigurationFileReader::decodeLines(bytes))
		lines.append(QString::fromStdWString(line));
	return lines;
}

QByteArray ConfigFileCodec::encodeLines(const QList<QString>& lines)
{
	QByteArray bytes;
	bool first = true;
	for (const QString& line : lines)
	{
		if (!first)
			bytes.append("\r\n");
		first = false;
		bytes.append(line.toUtf8());
	}
	return bytes;
}

ConfigFileCodec::ReadResult ConfigFileCodec::readConfig(const QString& path)
{
	ReadResult result;
#ifdef Q_OS_WIN
	DWORD error = ERROR_SUCCESS;
	winutil::UniqueHandle file = openFileWithSharingRetry(
		path.toStdWString().c_str(), GENERIC_READ, FILE_SHARE_READ, OPEN_EXISTING, error, nullptr);
	if (!file)
	{
		result.errorMessage = QString::fromStdWString(win32::errorMessage(error));
		return result;
	}
	LARGE_INTEGER size;
	const auto fileSize = GetFileSizeEx(file.get(), &size) ? size.QuadPart : 0;
#else
	QFile file(path);
	if (!file.open(QIODevice::ReadOnly))
	{
		result.errorMessage = file.errorString();
		return result;
	}
	const auto fileSize = file.size();
#endif
	const auto oversized = [&](uint64_t bytes) {
		if (bytes <= configfile::kMaximumConfigurationBytes)
			return false;
		result.errorMessage = QString::fromStdWString(configfile::configurationSizeProblem(path.toStdWString(), bytes));
		return true;
	};
	if (fileSize > 0 && oversized(static_cast<uint64_t>(fileSize)))
		return result;

	std::string buffer;
	char buf[8192];
	for (;;)
	{
#ifdef Q_OS_WIN
		DWORD bytesRead = 0;
		if (!ReadFile(file.get(), buf, sizeof(buf), &bytesRead, nullptr))
		{
			result.errorMessage = QString::fromStdWString(win32::errorMessage(GetLastError()));
			return result;
		}
#else
		const qint64 bytesRead = file.read(buf, sizeof(buf));
		if (bytesRead < 0)
		{
			result.errorMessage = file.errorString();
			return result;
		}
#endif
		if (bytesRead == 0)
			break;
		if (oversized(buffer.size() + static_cast<size_t>(bytesRead)))
			return result;
		buffer.append(buf, static_cast<size_t>(bytesRead));
	}
	result.lines = decodeLines(buffer);
	result.ok = true;
	return result;
}
