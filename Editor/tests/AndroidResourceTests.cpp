/*
	This file is part of EqualizerAPO-XT.
	Copyright (C) 2026 115dkk
	SPDX-License-Identifier: GPL-2.0-or-later
*/
#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QLocale>
#include <QXmlStreamReader>
#include <cstdio>

// Build with host QtCore and the unchanged Editor.qrc. Compare its resource
// arrays to the APK's ELF separately; this test checks every resource against
// its original file without launching the Android application.
int main(int argc, char** argv)
{
	QCoreApplication app(argc, argv);
	if (argc != 2)
		return 2;
	QLocale::setDefault(QLocale::c());
	QFile manifest(QString::fromUtf8(argv[1]));
	if (!manifest.open(QIODevice::ReadOnly))
		return 2;
	QXmlStreamReader xml(&manifest);
	const QDir sourceDirectory = QFileInfo(manifest).absoluteDir();
	QString prefix;
	int checked = 0;
	int failures = 0;
	qint64 bytes = 0;
	while (!xml.atEnd())
	{
		xml.readNext();
		if (!xml.isStartElement())
			continue;
		if (xml.name() == QLatin1String("qresource"))
			prefix = xml.attributes().value(QLatin1String("prefix")).toString();
		if (xml.name() != QLatin1String("file"))
			continue;
		const QString alias = xml.attributes().value(QLatin1String("alias")).toString();
		const QString name = xml.readElementText();
		const QString resourcePath = QStringLiteral(":") + QDir::cleanPath(QStringLiteral("/") + prefix
			+ QLatin1Char('/') + (alias.isEmpty() ? name : alias));
		QFile original(sourceDirectory.filePath(name));
		QFile packaged(resourcePath);
		if (!original.open(QIODevice::ReadOnly) || !packaged.open(QIODevice::ReadOnly)
			|| original.readAll() != packaged.readAll())
		{
			std::fprintf(stderr, "Resource mismatch: %s\n", resourcePath.toUtf8().constData());
			++failures;
		}
		bytes += original.size();
		++checked;
	}
	if (xml.hasError())
		++failures;
	std::printf("APK resources: %d checked, %lld bytes, %d failure(s)\n", checked,
		static_cast<long long>(bytes), failures);
	return failures == 0 && checked > 0 ? 0 : 1;
}
