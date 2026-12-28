/*
	This file is part of EqualizerAPO-XT.
	Copyright (C) 2026 115dkk
	SPDX-License-Identifier: GPL-2.0-or-later
*/
#include "PhoneShots.h"

#include <cstdio>
#include <functional>

#include <QApplication>
#include <QCoreApplication>
#include <QDir>
#include <QElapsedTimer>
#include <QEventLoop>
#include <QFile>
#include <QAbstractSlider>
#include <QAbstractSpinBox>
#include <QAction>
#include <QCheckBox>
#include <QComboBox>
#include <QFileInfo>
#include <QJsonArray>
#include <QMap>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLabel>
#include <QLineEdit>
#include <QMouseEvent>
#include <QPainter>
#include <QTimer>
#include <QUrl>
#include <QToolButton>
#include <QLayout>
#include <QLocale>
#include <QPixmap>
#include <QPushButton>
#include <QRegularExpression>
#include <QScrollArea>
#include <QScreen>
#include <QScrollBar>
#include <QSettings>
#include <QShortcut>
#include <QSlider>
#include <QSpinBox>
#include <QStyleFactory>
#include <QTabWidget>
#include <QTemporaryDir>
#include <QTest>
#include <QThread>
#include <QTranslator>

#include "Editor/CustomStyle.h"
#include "Editor/FilterTable.h"
#include "Editor/MainWindow.h"
#include "Editor/MainWindowParts/OpenDocument.h"
#include "Editor/SkinManager.h"
#include "Editor/helpers/EditorSettingsStore.h"
#include "Editor/helpers/PointSizeDpi.h"
#include "Editor/helpers/SpinBoxEditFieldFix.h"
#include "Editor/phone/BottomSheet.h"
#include "Editor/phone/PhoneLayout.h"
#include "Editor/phone/PhoneStyle.h"
#include "Editor/phone/VstEditorCanvas.h"
#include "Editor/phone/VstEditorView.h"
#include "Editor/preview/PhoneShotsUpdates.h"
#include "Editor/preview/PhoneShotsVst.h"
#include "Editor/preview/PreviewEditorSource.h"
#include "Editor/widgets/cards/VstPluginLibrary.h"
#include "Editor/phone/ProcessingControl.h"
#include "Editor/widgets/ElidedLabel.h"
#include "Editor/widgets/FilterCardRow.h"
#include "Editor/skins/ISkin.h"
#include "Editor/skins/SkinThemeData.h"
#include "services/registry/RegistryPaths.h"
#include "services/settings/EditorSettings.h"

namespace PhoneShots
{
namespace
{
struct Options
{
	QString outputDirectory;
	QSize size{412, 915};
	QStringList skins;
	QString config;
	QString language = QStringLiteral("en");
	// "phone" renders the phone shell and its gallery scenes; "desktop" the
	// desktop window exactly as before the shell existed.
	bool phoneShell = true;
	// A bottom inset in px standing in for Android's navigation bar: studio
	// dark is rendered once more with it (the _inset<px> scenes).
	int bottomInset = 0;
};

void usage()
{
	std::fprintf(stderr,
		"usage: Editor --phone-shots <outDir> [--shot-size <W>x<H>] "
		"[--shot-skins id,id,...] [--shot-config <file>] [--shot-language <code>] "
		"[--shot-shell phone|desktop] [--shot-inset <px>]\n");
}

bool parseOptions(const QStringList& arguments, Options& options)
{
	const int command = arguments.indexOf(QStringLiteral("--phone-shots"));
	if (command < 0 || command + 1 >= arguments.size())
		return false;
	options.outputDirectory = arguments[command + 1];
	if (options.outputDirectory.startsWith(QLatin1Char('-')))
		return false;

	bool skinsGiven = false;
	for (int index = command + 2; index < arguments.size(); index += 2)
	{
		if (index + 1 >= arguments.size())
			return false;
		const QString option = arguments[index];
		const QString value = arguments[index + 1];
		if (option == QLatin1String("--shot-size"))
		{
			const QRegularExpressionMatch match = QRegularExpression(
				QStringLiteral("^([1-9][0-9]*)x([1-9][0-9]*)$")).match(value);
			if (!match.hasMatch())
				return false;
			options.size = QSize(match.captured(1).toInt(), match.captured(2).toInt());
			if (!options.size.isValid())
				return false;
		}
		else if (option == QLatin1String("--shot-skins"))
		{
			options.skins.clear();
			for (const QString& requested : value.split(QLatin1Char(','), Qt::SkipEmptyParts))
			{
				const QString id = requested.trimmed();
				if (!id.isEmpty() && !options.skins.contains(id))
					options.skins.append(id);
			}
			if (options.skins.isEmpty())
				return false;
			skinsGiven = true;
		}
		else if (option == QLatin1String("--shot-config"))
			options.config = value;
		else if (option == QLatin1String("--shot-shell"))
		{
			if (value == QLatin1String("phone"))
				options.phoneShell = true;
			else if (value == QLatin1String("desktop"))
				options.phoneShell = false;
			else
				return false;
		}
		else if (option == QLatin1String("--shot-inset"))
		{
			bool number = false;
			options.bottomInset = value.toInt(&number);
			if (!number || options.bottomInset <= 0)
				return false;
		}
		else if (option == QLatin1String("--shot-language"))
		{
			if (value.isEmpty())
				return false;
			options.language = value;
		}
		else
			return false;
	}

	const QStringList available = SkinThemeData::ids();
	if (!skinsGiven)
	{
		options.skins = available;
		options.skins.append(QStringLiteral("heritage"));
	}
	for (const QString& id : options.skins)
	{
		if (id != QLatin1String("heritage") && !available.contains(id))
		{
			std::fprintf(stderr, "unknown shot skin: %s\n", qPrintable(id));
			return false;
		}
	}
	return true;
}

QStringList representativeLines()
{
	return {
		QString(),
		QStringLiteral("plain note line without a command"),
		QStringLiteral("# Living room preset - tuned by ear"),
		QStringLiteral("Preamp: -6 dB"),
		QStringLiteral("# Preamp: -3 dB"),
		QStringLiteral("Filter 1: ON PK Fc 1000 Hz Gain 6 dB Q 0.71"),
		QStringLiteral("Filter: ON IIR Order 2 Coefficients 0.2929 0.5858 0.2929 1.0 -0.0 0.1716"),
		QStringLiteral("Filter 4: ON AP Fc 900 Hz BW Oct 1"),
		QStringLiteral("Delay: 0 ms"),
		QStringLiteral("Hilbert: Shift=SL,SR Align=L,R Direction=-90"),
		QStringLiteral("Velvet: Mode=Dynamic Amount=85% Length=27.5625ms Density=1088.435/s Evolution=5s Transition=250ms Decay=-60dB Variation=2050083136"),
		QStringLiteral("Contour: Amount=50% Frequency=3500Hz"),
		QStringLiteral("BassShape: Mode=Deep Amount=30%"),
		QStringLiteral("TrebleLift: Amount=30% Frequency=8000Hz"),
		QStringLiteral("Harmonics: Amount=30% Drive=0dB From=3000Hz"),
		QStringLiteral("StereoWidth: Width=130% Above=0Hz"),
		QStringLiteral("Compressor: Threshold -16 dB Ratio 3 Attack 3 ms Release 120 ms"),
		QStringLiteral("Limiter: Ceiling -3 dB Release 70 ms"),
		QStringLiteral("GraphicEQ: 25 -4.5; 100 -2; 1000 0; 8000 3.5; 16000 1"),
		QStringLiteral("Copy: VC=0.5*L+0.5*R R=L"),
		QStringLiteral("Channel: L R"),
		QStringLiteral("NewChannel: VC VRL VRR"),
		QStringLiteral("Send: {0d6a0000-0000-4000-8000-000000000002} L=L+0.5*R R=R Latency=20"),
		QStringLiteral("Include: missing.txt"),
		QStringLiteral("Convolution: missing.wav"),
		QStringLiteral("MultiConvolution: L=0+1 R=2+3 missing.wav"),
		QStringLiteral("VSTPlugin: Library missing.vst3 Input Stereo Output Stereo"),
		QStringLiteral("Device: all"),
		QStringLiteral("Stage: pre-mix post-mix"),
		QStringLiteral("LoudnessCorrection: State 1 ReferenceLevel 0 ReferenceOffset 0 Attenuation 1.0"),
		QStringLiteral("SubwooferRouting: Profile \"missing.swxt.json\""),
		QStringLiteral("If: inputChannelCount == 2"),
		QStringLiteral("ElseIf: inputChannelCount == 6"),
		QStringLiteral("Else:"),
		QStringLiteral("EndIf:"),
		QStringLiteral("Eval: bass = 3")
	};
}

// The module the phone's sample includes: a file beside config.txt, opened
// from its Include card for the module picture.
const QString moduleName = QStringLiteral("bass-boost.txt");

bool writeModule(const QString& path)
{
	QFile file(path);
	const QByteArray bytes = "# Low shelf with its headroom\nPreamp: -6 dB\nFilter 1: ON LS Fc 105 Hz Gain 4 dB\n";
	return file.open(QIODevice::WriteOnly | QIODevice::Truncate) && file.write(bytes) == bytes.size();
}

bool writeDefaultConfiguration(const QString& path, const QString& stagedVstLibrary = QString(),
	bool withModule = false)
{
	QFile file(path);
	if (!file.open(QIODevice::WriteOnly | QIODevice::Truncate))
		return false;
	QStringList lines = representativeLines();
	// The phone gallery shows the VST card loaded (PhoneShotsVst.h) and an
	// Include card whose file is there; the desktop pictures keep the sample
	// as it always was.
	if (!stagedVstLibrary.isEmpty())
	{
		for (QString& line : lines)
		{
			if (line.startsWith(QLatin1String("VSTPlugin:")))
				line = QStringLiteral("VSTPlugin: Library %1 Input Stereo Output Stereo").arg(stagedVstLibrary);
		}
	}
	if (withModule)
		lines.insert(lines.indexOf(QStringLiteral("Include: missing.txt")), QStringLiteral("Include: ") + moduleName);
	QByteArray bytes = lines.join(QLatin1Char('\n')).toUtf8();
	bytes.append('\n');
	return file.write(bytes) == bytes.size();
}

void settleEvents()
{
	QElapsedTimer elapsed;
	elapsed.start();
	QEventLoop eventLoop;
	while (elapsed.elapsed() < 10000)
	{
		const bool processed = eventLoop.processEvents(QEventLoop::AllEvents);
		QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
		const bool processedAfterDeletes = eventLoop.processEvents(QEventLoop::AllEvents);
		if (elapsed.elapsed() >= 300 && !processed && !processedAfterDeletes)
			break;
		QThread::msleep(5);
	}
}

// A failure of the run, printed with the findings on standard output. The
// product log writes wide characters to stderr, and a stream that has taken
// wide output drops narrow output from then on (the C streams' orientation),
// so a message sent to stderr after the first log line never arrived and the
// run failed without a word.
void reportFailure(const QString& message)
{
	std::printf("PHONE_FAIL %s\n", qPrintable(message));
	std::fflush(stdout);
}

// Waits until the analysis has reported more often than seen. The phone's
// sample is config.txt, the file the analysis starts from, so the graph bar's
// peak and the graph come from a real run that takes its time; a picture
// taken before the result shows neither.
bool awaitAnalysis(const int& reported, int seen)
{
	QElapsedTimer waited;
	waited.start();
	while (reported <= seen && waited.elapsed() < 30000)
		settleEvents();
	settleEvents();
	if (reported > seen)
		return true;
	reportFailure(QStringLiteral("the analysis did not report a result"));
	return false;
}

QScrollArea* owningScrollArea(FilterTable* table)
{
	for (QWidget* parent = table == nullptr ? nullptr : table->parentWidget();
		parent != nullptr; parent = parent->parentWidget())
	{
		if (auto* area = qobject_cast<QScrollArea*>(parent))
			return area;
	}
	return nullptr;
}

bool savePicture(const QPixmap& picture, const QString& path, const MainWindow& window,
	const FilterTable& table)
{
	if (picture.isNull() || !picture.save(path, "PNG"))
		return false;
	const QImage image = picture.toImage();
	std::printf("PHONE_SHOT %s %dx%d minimumWindowWidth=%d contentWidth=%d\n",
		qPrintable(path), image.width(), image.height(), window.minimumSizeHint().width(), table.width());
	std::fflush(stdout);
	return true;
}

void setShotPreferences(const QString& skin, bool dark, bool heritage)
{
	QSettings settings = EditorSettings::openStore();
	settings.clear();
	EditorSettings::writeSkinChoice(settings, { skin, dark });
	EditorSettings::writeListMode(settings, heritage
		? EditorSettings::ListMode::LegacyEditor : EditorSettings::ListMode::Cards);
	settings.setValue(QLatin1String(EditorSettings::Keys::InstantMode), false);
	settings.sync();
	QSettings perFile = EditorSettings::openPerFileStore();
	perFile.clear();
	perFile.sync();
}

void printCardMetrics(const QString& skin, const QString& mode, FilterTable& table, FilterCardRow* card,
	const QString& cardName);

bool renderShot(const Options& options, const QString& configPath, const QString& skin,
	bool dark, const QDir& output)
{
	const bool heritage = skin == QLatin1String("heritage");
	setShotPreferences(heritage ? QStringLiteral("studio") : skin, dark, heritage);
	if (heritage)
		SkinManager::instance()->applyHeritage();
	else
		SkinManager::instance()->applySkin(skin, dark);

	MainWindow window(QDir(EditorSettingsStore::configDirectory()), nullptr);
	window.probe().suppressPreferenceWrites();
	window.resize(options.size);
	window.load(configPath);
	window.show();
	settleEvents();

	FilterTable* table = window.probe().currentFilterTable();
	QScrollArea* area = owningScrollArea(table);
	if (table == nullptr || area == nullptr || table->layout() == nullptr)
	{
		reportFailure(QStringLiteral("filter list was not created for %1").arg(skin));
		return false;
	}

	const QString mode = dark ? QStringLiteral("dark") : QStringLiteral("light");
	const QString base = skin + QLatin1Char('_') + mode;
	bool ok = savePicture(window.grab(), output.filePath(base + QStringLiteral("_window.png")), window, *table);

	area->setWidgetResizable(false);
	const QSize contentHint = table->layout()->sizeHint();
	const int contentWidth = qMax(table->width(), area->viewport()->width());
	const int contentHeight = qMax(table->height(), contentHint.height());
	table->resize(qMax(1, contentWidth), qMax(1, contentHeight));
	table->layout()->activate();
	settleEvents();
	if (qEnvironmentVariableIsSet("PHONE_METRICS"))
	{
		for (FilterCardRow* card : table->findChildren<FilterCardRow*>())
		{
			const auto* title = static_cast<ElidedLabel*>(card->findChild<QLabel*>(QStringLiteral("FilterCardTitle")));
			if (card->isVisibleTo(table))
				printCardMetrics(skin, mode, *table, card, title != nullptr ? title->fullText() : QString());
		}
	}
	ok = savePicture(table->grab(), output.filePath(base + QStringLiteral("_cards.png")), window, *table) && ok;
	area->setWidgetResizable(true);
	window.hide();
	settleEvents();
	return ok;
}

// The phone gallery: every scene opened through the real widgets, the way a
// tap would open it.
struct Manifest
{
	QJsonArray entries;
};

// Lists a boxed one-line control taller than the phone control height
// (docs/PhoneLayout.md): a field, spin box, combo box, push button, tool
// button (icon-only ones too), chip or knob readout under root. A control the
// phone draws inside a taller tap area (the card header's buttons) is
// measured by the cap it draws. Not listed: the app bar's own controls and
// the collapsed graph bar (shell chrome on its own metrics), the rows of a
// list sheet with what they carry (list rows, not boxed controls), the
// Heritage presentation, and multi-line controls.
void reportTall(const QWidget& root, const QString& name, const QString& skin)
{
	if (skin == QLatin1String("heritage"))
		return;
	for (QWidget* widget : root.findChildren<QWidget*>())
	{
		if (!widget->isVisibleTo(&root))
			continue;
		const auto* tool = qobject_cast<QToolButton*>(widget);
		const auto* push = qobject_cast<QPushButton*>(widget);
		const bool editLine = qobject_cast<QLineEdit*>(widget) != nullptr
			&& qobject_cast<QAbstractSpinBox*>(widget->parentWidget()) == nullptr
			&& qobject_cast<QComboBox*>(widget->parentWidget()) == nullptr;
		const bool boxed = editLine || qobject_cast<QAbstractSpinBox*>(widget) != nullptr
			|| qobject_cast<QComboBox*>(widget) != nullptr
			|| (push != nullptr && !push->text().contains(QLatin1Char('\n')))
			|| tool != nullptr
			|| widget->objectName() == QLatin1String("EditableValue");
		// A line edit's own action buttons (its clear button) are part of the
		// field: listed only when they stick out of it, as the skins' tool
		// button minimum once made them hang under a one-line field.
		if (const auto* field = qobject_cast<QLineEdit*>(widget->parentWidget()))
		{
			if (tool != nullptr && !field->rect().contains(widget->geometry()))
				std::printf("PHONE_TALL %s widget=%s in=QLineEdit#%s text=\"\" height=%d limit=%d\n", qPrintable(name),
					widget->metaObject()->className(), qPrintable(field->objectName()), widget->height(), field->height());
			continue;
		}
		if (!boxed)
			continue;
		bool exempt = false;
		for (const QWidget* parent = widget; parent != nullptr && parent != &root && !exempt; parent = parent->parentWidget())
			exempt = parent->inherits("PhoneAppBar") || parent->inherits("PhoneGraphBar") || parent->inherits("SheetRow");
		if (exempt)
			continue;
		const QVariant cap = widget->property("phoneCap");
		const int height = cap.isValid() ? cap.toInt() : widget->height();
		const int limit = PhoneStyle::controlHeight(widget);
		if (height <= limit)
			continue;
		QString text;
		if (const auto* button = qobject_cast<QAbstractButton*>(widget))
			text = button->text();
		else if (const auto* combo = qobject_cast<QComboBox*>(widget))
			text = combo->currentText();
		else if (const auto* line = qobject_cast<QLineEdit*>(widget))
			text = line->text().isEmpty() ? line->placeholderText() : line->text();
		else if (const auto* spin = qobject_cast<QAbstractSpinBox*>(widget))
			text = spin->text();
		else if (const auto* label = qobject_cast<QLabel*>(widget))
			text = label->text();
		std::printf("PHONE_TALL %s widget=%s#%s text=\"%s\" height=%d limit=%d\n", qPrintable(name),
			widget->metaObject()->className(), qPrintable(widget->objectName()), qPrintable(text.left(32)), height, limit);
	}
	std::fflush(stdout);
}

// Lists a card header's power switch that the skin draws as a pill
// (PhoneControlMetrics::powerPill) but that came out with a square corner:
// a corner pixel of its cap carries the cap's outline or fill instead of
// the header under it, sampled two pixels above the cap.
void reportSquare(const QPixmap& picture, const QWidget& root, const QString& name)
{
	if (!PhoneStyle::controlMetrics().powerPill)
		return;
	const QImage image = picture.toImage().convertToFormat(QImage::Format_RGB32);
	const qreal ratio = picture.devicePixelRatio();
	const int cap = PhoneStyle::controlMetrics().control;
	for (QToolButton* power : root.findChildren<QToolButton*>(QStringLiteral("FilterCardIconButton")))
	{
		if (!power->property("powerToggle").toBool() || !power->isVisibleTo(&root))
			continue;
		const QPoint origin = power->mapTo(&root, QPoint(0, (power->height() - cap) / 2));
		// A switch under an open sheet's panel, or under the view of a
		// plug-in's editor, is not on show.
		const auto* editorView = root.findChild<VstEditorView*>();
		bool covered = editorView != nullptr && editorView->isVisible();
		for (BottomSheet* sheet : root.findChildren<BottomSheet*>())
		{
			if (sheet->isVisible() && sheet->panel() != nullptr
				&& QRect(sheet->panel()->mapTo(&root, QPoint(0, 0)), sheet->panel()->size())
					.intersects(QRect(origin - QPoint(0, 3), QSize(power->width(), cap + 6))))
				covered = true;
		}
		if (covered)
			continue;
		const QRect device(qRound(origin.x() * ratio), qRound(origin.y() * ratio), qRound(power->width() * ratio),
			qRound(cap * ratio));
		const int above = device.top() - qRound(2 * ratio);
		if (above < 0 || device.bottom() >= image.height() || device.right() >= image.width() || device.left() < 0)
			continue;
		const auto distance = [](QRgb a, QRgb b) {
			return qAbs(qRed(a) - qRed(b)) + qAbs(qGreen(a) - qGreen(b)) + qAbs(qBlue(a) - qBlue(b));
		};
		int square = 0;
		for (const int x : { device.left(), device.right() })
		{
			const QRgb behind = image.pixel(x, above);
			for (const int y : { device.top(), device.bottom() })
			{
				if (distance(image.pixel(x, y), behind) > 48)
					++square;
			}
		}
		if (square > 0)
		{
			std::printf("PHONE_SQUARE %s widget=%s#%s corners=%d cap=%dx%d\n", qPrintable(name),
				power->metaObject()->className(), qPrintable(power->objectName()), square, power->width(), cap);
		}
	}
	std::fflush(stdout);
}

bool savePhonePicture(const QPixmap& picture, const QDir& output, const QString& file, const QString& skin,
	const QString& mode, const QString& scene, const MainWindow& window, const FilterTable& table, Manifest& manifest)
{
	if (scene != QLatin1String("states"))
	{
		QString name = file;
		name.chop(4);
		const QWidget& root = scene == QLatin1String("cards") ? static_cast<const QWidget&>(table) : window;
		reportTall(root, name, skin);
		if (skin != QLatin1String("heritage"))
			reportSquare(picture, root, name);
	}
	const QString path = output.filePath(file);
	if (!savePicture(picture, path, window, table))
		return false;
	manifest.entries.append(QJsonObject{
		{ QStringLiteral("file"), file }, { QStringLiteral("skin"), skin }, { QStringLiteral("mode"), mode },
		{ QStringLiteral("scene"), scene }, { QStringLiteral("width"), picture.width() },
		{ QStringLiteral("height"), picture.height() } });
	return true;
}

BottomSheet* openSheet(const MainWindow& window)
{
	const QList<BottomSheet*> sheets = window.findChildren<BottomSheet*>();
	for (BottomSheet* sheet : sheets)
	{
		if (sheet->isVisible())
			return sheet;
	}
	return nullptr;
}

void closeSheets(const MainWindow& window)
{
	while (BottomSheet* sheet = openSheet(window))
		sheet->dismiss();
	settleEvents();
}

// With PHONE_METRICS set: one line per card with the control metrics and
// the heights of its header, controls and card, and the gap under its
// lowest body control. The desktop shell prints the same lines, so the
// phone's sizes can be held against the desktop's (docs/PhoneLayout.md).
void printCardMetrics(const QString& skin, const QString& mode, FilterTable& table, FilterCardRow* card,
	const QString& cardName)
{
	QMap<QString, QMap<int, int>> heights;
	if (QWidget* header = card->findChild<QWidget*>(QStringLiteral("FilterCardHeader")))
		heights[QStringLiteral("header")][header->height()]++;
	for (QWidget* widget : card->findChildren<QWidget*>())
	{
		if (!widget->isVisibleTo(&table))
			continue;
		const char* kind = widget->property("powerToggle").toBool() ? "power"
			: widget->objectName() == QLatin1String("FilterCardIconButton") ? "headerButton"
			: qobject_cast<QAbstractSpinBox*>(widget) != nullptr ? "spin"
			: qobject_cast<QComboBox*>(widget) != nullptr ? "combo"
			: qobject_cast<QLineEdit*>(widget) != nullptr && qobject_cast<QAbstractSpinBox*>(widget->parentWidget()) == nullptr
				&& qobject_cast<QComboBox*>(widget->parentWidget()) == nullptr ? "line"
			: qobject_cast<QPushButton*>(widget) != nullptr ? "push"
			: qobject_cast<QToolButton*>(widget) != nullptr ? "tool"
			: qobject_cast<QCheckBox*>(widget) != nullptr ? "check"
			: qobject_cast<QAbstractSlider*>(widget) != nullptr ? "knob"
			: widget->objectName() == QLatin1String("FilterTypeBadge") ? "badge"
			: widget->objectName() == QLatin1String("EditableValue") ? "value" : nullptr;
		if (kind != nullptr)
			heights[QString::fromLatin1(kind)][widget->height()]++;
	}
	// The card's height, the gap from the header to the highest visible
	// body control (a field, button or knob) and from the lowest one to the
	// card's bottom edge.
	if (QWidget* cardFrame = card->findChild<QWidget*>(QStringLiteral("FilterCardRow")))
	{
		int lowest = -1;
		int highest = -1;
		QWidget* body = card->findChild<QWidget*>(QStringLiteral("FilterCardBody"));
		for (QWidget* widget : body != nullptr ? body->findChildren<QWidget*>() : QList<QWidget*>())
		{
			if (widget->isVisibleTo(&table) && (qobject_cast<QAbstractButton*>(widget) != nullptr
				|| qobject_cast<QLineEdit*>(widget) != nullptr || qobject_cast<QComboBox*>(widget) != nullptr
				|| qobject_cast<QAbstractSpinBox*>(widget) != nullptr || qobject_cast<QAbstractSlider*>(widget) != nullptr
				|| widget->objectName() == QLatin1String("EditableValue")))
			{
				lowest = qMax(lowest, widget->mapTo(cardFrame, QPoint(0, widget->height())).y());
				const int top = widget->mapTo(cardFrame, QPoint(0, 0)).y();
				highest = highest < 0 ? top : qMin(highest, top);
			}
		}
		QWidget* header = card->findChild<QWidget*>(QStringLiteral("FilterCardHeader"));
		if (highest >= 0 && header != nullptr)
			heights[QStringLiteral("topGap")][highest - header->mapTo(cardFrame, QPoint(0, header->height())).y()]++;
		heights[QStringLiteral("card")][cardFrame->height()]++;
		// Where each knob row starts, for its pitch.
		for (QAbstractSlider* knob : card->findChildren<QAbstractSlider*>())
		{
			if (knob->isVisibleTo(&table))
				heights[QStringLiteral("knobTop")][knob->mapTo(cardFrame, QPoint(0, 0)).y()]++;
		}
		if (lowest >= 0)
			heights[QStringLiteral("bottomGap")][cardFrame->height() - lowest]++;
	}
	QString line;
	for (auto kind = heights.constBegin(); kind != heights.constEnd(); ++kind)
	{
		line += QLatin1Char(' ') + kind.key() + QLatin1Char('=');
		for (auto h = kind.value().constBegin(); h != kind.value().constEnd(); ++h)
			line += QStringLiteral("%1x%2,").arg(h.key()).arg(h.value());
	}
	const PhoneControlMetrics& metrics = PhoneStyle::controlMetrics();
	std::printf("PHONE_METRIC %s_%s card=\"%s\" font=%d control=%d powerWidth=%d%s\n",
		qPrintable(skin), qPrintable(mode), qPrintable(cardName), card->fontMetrics().height(), metrics.control,
		metrics.powerWidth, qPrintable(line));
}

// Lists what does not fit a phone in the card bodies: a visible widget that
// reaches past the list's right edge, a control squeezed under its least
// width, and a typed value field under the skin's phone control height.
int reportBodyFit(const QString& skin, const QString& mode, FilterTable& table)
{
	int findings = 0;
	const int limit = table.width();
	for (FilterCardRow* card : table.findChildren<FilterCardRow*>())
	{
		if (!card->isVisibleTo(&table))
			continue;
		const QString cardName = card->findChild<QLabel*>(QStringLiteral("FilterCardTitle")) != nullptr
			? static_cast<ElidedLabel*>(card->findChild<QLabel*>(QStringLiteral("FilterCardTitle")))->fullText()
			: QString();
		const int windowWidth = table.window() != nullptr ? table.window()->width() : 0;
		// A card's name is shown whole; an elided title is a finding (at 360 px
		// the rules allow it, so the line names the window width).
		if (auto* title = static_cast<ElidedLabel*>(card->findChild<QLabel*>(QStringLiteral("FilterCardTitle")));
			title != nullptr && title->isVisibleTo(&table) && !title->fullText().isEmpty()
			&& title->fontMetrics().elidedText(title->fullText(), Qt::ElideRight, title->contentsRect().width())
				!= title->fullText())
		{
			std::printf("PHONE_TITLE %s_%s window=%d card=\"%s\" width=%d needs=%d\n", qPrintable(skin),
				qPrintable(mode), windowWidth, qPrintable(cardName), title->contentsRect().width(),
				title->fontMetrics().horizontalAdvance(title->fullText()));
			++findings;
		}
		// A summary drawn whole but wider than its label is cut without an
		// ellipsis (a skin's setText bypasses the label's elision).
		if (auto* summary = static_cast<ElidedLabel*>(card->findChild<QLabel*>(QStringLiteral("FilterCardSummary")));
			summary != nullptr && summary->isVisibleTo(&table) && !summary->text().isEmpty()
			&& summary->fontMetrics().elidedText(summary->fullText(), Qt::ElideRight, summary->contentsRect().width())
				== summary->fullText()
			&& summary->fontMetrics().horizontalAdvance(summary->text()) > summary->contentsRect().width())
		{
			std::printf("PHONE_ELIDE %s_%s window=%d card=\"%s\" summary cut: \"%s\"\n", qPrintable(skin),
				qPrintable(mode), windowWidth, qPrintable(cardName), qPrintable(summary->text()));
			++findings;
		}
		if (qEnvironmentVariableIsSet("PHONE_METRICS"))
			printCardMetrics(skin, mode, table, card, cardName);
		QWidget* frame = card->findChild<QWidget*>(QStringLiteral("FilterCardRow"));
		for (QWidget* widget : card->findChildren<QWidget*>())
		{
			if (!widget->isVisibleTo(&table) || widget->width() <= 0)
				continue;
			// A button must lie wholly inside what its card shows: inside the
			// card's frame and inside every parent between them.
			if (qobject_cast<QAbstractButton*>(widget) != nullptr && frame != nullptr && frame->isAncestorOf(widget))
			{
				const QRect rect(widget->mapTo(frame, QPoint(0, 0)), widget->size());
				QRect shown = rect;
				for (QWidget* parent = widget->parentWidget(); parent != nullptr && parent != frame->parentWidget();
					parent = parent->parentWidget())
					shown &= QRect(parent->mapTo(frame, QPoint(0, 0)), parent->size());
				if (shown != rect)
				{
					std::printf("PHONE_CLIP %s_%s window=%d card=\"%s\" widget=%s#%s button cut: %d,%d %dx%d shows %dx%d\n",
						qPrintable(skin), qPrintable(mode), windowWidth, qPrintable(cardName),
						widget->metaObject()->className(), qPrintable(widget->objectName()), rect.x(), rect.y(),
						rect.width(), rect.height(), shown.width(), shown.height());
					++findings;
				}
			}
			const QPoint origin = widget->mapTo(&table, QPoint(0, 0));
			const int right = origin.x() + widget->width();
			const QString name = QStringLiteral("%1#%2").arg(QString::fromLatin1(widget->metaObject()->className()),
				widget->objectName());
			// A widget inside a scroll area's viewport that stays inside the
			// list pans within that area; it is not past the card's edge.
			bool pansInside = false;
			for (QWidget* parent = widget->parentWidget(); parent != nullptr && parent != card && !pansInside;
				parent = parent->parentWidget())
			{
				if (parent->objectName() == QLatin1String("qt_scrollarea_viewport"))
					pansInside = parent->mapTo(&table, QPoint(0, 0)).x() + parent->width() <= limit + 1;
			}
			if (right > limit + 1 && !pansInside)
			{
				std::printf("PHONE_CLIP %s_%s card=\"%s\" widget=%s right=%d limit=%d\n", qPrintable(skin),
					qPrintable(mode), qPrintable(cardName), qPrintable(name), right, limit);
				++findings;
			}
			const bool control = qobject_cast<QLabel*>(widget) != nullptr || qobject_cast<QAbstractButton*>(widget) != nullptr
				|| qobject_cast<QLineEdit*>(widget) != nullptr || qobject_cast<QComboBox*>(widget) != nullptr
				|| qobject_cast<QAbstractSpinBox*>(widget) != nullptr;
			// A card header's icon button is held to its desktop cap (a square
			// of the header control height, the power switch at the skin's
			// own size); its least width counts padding the cap never draws
			// (docs/PhoneLayout.md), so a header button at least that tall and
			// wide is not a squeeze.
			// The narrowed chevron (a header short of room for its title) is
			// its 16 px glyph with 8 px each side; it counts too while the glyph
			// has that room.
			const auto* headerButton = qobject_cast<QToolButton*>(widget);
			const bool headerTarget = headerButton != nullptr
				&& widget->objectName() == QLatin1String("FilterCardIconButton")
				&& widget->parentWidget() != nullptr
				&& widget->parentWidget()->objectName() == QLatin1String("FilterCardHeader")
				&& widget->height() >= PhoneStyle::controlMetrics().control
				&& (widget->width() >= (widget->property("powerToggle").toBool() ? PhoneStyle::controlMetrics().powerWidth
					: PhoneStyle::controlMetrics().control)
					|| (headerButton->text().isEmpty() && widget->width() >= headerButton->iconSize().width() + 16));
			if (control && !headerTarget && widget->sizePolicy().horizontalPolicy() != QSizePolicy::Ignored
				&& widget->width() + 1 < widget->minimumSizeHint().width()
				&& qobject_cast<ElidedLabel*>(widget) == nullptr)
			{
				std::printf("PHONE_SQUEEZE %s_%s card=\"%s\" widget=%s width=%d least=%d\n", qPrintable(skin),
					qPrintable(mode), qPrintable(cardName), qPrintable(name), widget->width(),
					widget->minimumSizeHint().width());
				++findings;
			}
			// A button whose label is wider than the button shows it cut, and a
			// name elided to fewer than eight characters says nothing.
			if (auto* button = qobject_cast<QAbstractButton*>(widget); button != nullptr && !button->text().isEmpty())
			{
				QString label = button->text();
				label.remove(QLatin1Char('&'));
				const int textWidth = button->fontMetrics().horizontalAdvance(label);
				const int iconWidth = button->icon().isNull() ? 0 : button->iconSize().width() + 4;
				if (textWidth + iconWidth > button->width() - 4)
				{
					std::printf("PHONE_ELIDE %s_%s card=\"%s\" widget=%s text=\"%s\" width=%d needs=%d\n",
						qPrintable(skin), qPrintable(mode), qPrintable(cardName), qPrintable(name), qPrintable(label),
						button->width(), textWidth + iconWidth);
					++findings;
				}
			}
			if (auto* elided = qobject_cast<ElidedLabel*>(widget); elided != nullptr && !elided->fullText().isEmpty()
				&& widget->objectName() != QLatin1String("FilterCardTitle")
				&& widget->objectName() != QLatin1String("FilterCardSummary"))
			{
				const QString shown = elided->fontMetrics().elidedText(elided->fullText(), Qt::ElideMiddle,
					elided->contentsRect().width());
				const int visible = int(shown.size()) - (shown == elided->fullText() ? 0 : 1);
				if (shown != elided->fullText() && visible < 8)
				{
					std::printf("PHONE_ELIDE %s_%s card=\"%s\" widget=%s text=\"%s\" shows=\"%s\"\n",
						qPrintable(skin), qPrintable(mode), qPrintable(cardName), qPrintable(name),
						qPrintable(elided->fullText()), qPrintable(shown));
					++findings;
				}
			}
			const bool field = qobject_cast<QLineEdit*>(widget) != nullptr || qobject_cast<QAbstractSpinBox*>(widget) != nullptr
				|| qobject_cast<QComboBox*>(widget) != nullptr;
			const bool inBody = widget->parentWidget() != nullptr
				&& card->findChild<QWidget*>(QStringLiteral("FilterCardBody")) != nullptr
				&& card->findChild<QWidget*>(QStringLiteral("FilterCardBody"))->isAncestorOf(widget);
			if (field && inBody && qobject_cast<QLineEdit*>(widget->parentWidget()) == nullptr
				&& qobject_cast<QAbstractSpinBox*>(widget->parentWidget()) == nullptr
				&& qobject_cast<QComboBox*>(widget->parentWidget()) == nullptr
				&& widget->height() < PhoneStyle::controlHeight())
			{
				std::printf("PHONE_FIELD %s_%s card=\"%s\" widget=%s height=%d\n", qPrintable(skin),
					qPrintable(mode), qPrintable(cardName), qPrintable(name), widget->height());
				++findings;
			}
		}
	}
	std::fflush(stdout);
	return findings;
}

bool renderCardsPicture(const MainWindow& window, FilterTable& table, QScrollArea& area, const QDir& output,
	const QString& file, const QString& skin, const QString& mode, Manifest& manifest)
{
	area.setWidgetResizable(false);
	const QSize contentHint = table.layout()->sizeHint();
	const int contentWidth = qMax(table.width(), area.viewport()->width());
	const int contentHeight = qMax(table.height(), contentHint.height());
	table.resize(qMax(1, contentWidth), qMax(1, contentHeight));
	table.layout()->activate();
	settleEvents();
	reportBodyFit(skin, mode, table);
	const bool ok = savePhonePicture(table.grab(), output, file, skin, mode, QStringLiteral("cards"), window, table, manifest);
	area.setWidgetResizable(true);
	settleEvents();
	return ok;
}

// Lists what an open sheet leaves under the bottom inset: a control of the
// sheet, as far as it shows, inside the band the system bars cover.
void reportSheetInset(const MainWindow& window, const QString& name)
{
	const int inset = PhoneLayout::bottomInset(&window);
	BottomSheet* sheet = openSheet(window);
	if (inset <= 0 || sheet == nullptr)
		return;
	const QRect covered(0, window.height() - inset, window.width(), inset);
	for (QWidget* widget : sheet->findChildren<QWidget*>())
	{
		if (!widget->isVisible() || (qobject_cast<QAbstractButton*>(widget) == nullptr
			&& qobject_cast<QAbstractSlider*>(widget) == nullptr && qobject_cast<QLineEdit*>(widget) == nullptr
			&& qobject_cast<QComboBox*>(widget) == nullptr && qobject_cast<QAbstractSpinBox*>(widget) == nullptr))
			continue;
		QRect shown(widget->mapTo(&window, QPoint(0, 0)), widget->size());
		for (QWidget* parent = widget->parentWidget(); parent != nullptr && parent != &window; parent = parent->parentWidget())
			shown &= QRect(parent->mapTo(&window, QPoint(0, 0)), parent->size());
		if (shown.intersects(covered))
		{
			std::printf("PHONE_INSET %s widget=%s#%s shows %d..%d inset from %d\n", qPrintable(name),
				widget->metaObject()->className(), qPrintable(widget->objectName()), shown.top(), shown.bottom(),
				covered.top());
		}
	}
	std::fflush(stdout);
}

// The sample's module: its Include card's pencil opens the file over home,
// the app bar's arrow comes back and closes it, and so does Back. Without
// the module (a configuration given on the command line) there is nothing
// to show.
bool shootModule(MainWindow& window, const FilterTable& home, const std::function<bool(const QString&)>& shoot)
{
	auto pencil = [&]() -> QAbstractButton* {
		for (QAbstractButton* button : home.findChildren<QAbstractButton*>())
		{
			if (button->property("refActionRole").toString() != QLatin1String("openTarget") || !button->isEnabled())
				continue;
			for (QWidget* parent = button->parentWidget(); parent != nullptr; parent = parent->parentWidget())
			{
				if (parent->inherits("IncludeCardEditor"))
					return button;
			}
		}
		return nullptr;
	};
	auto atHome = [&]() {
		const QTabWidget* tabs = window.findChild<QTabWidget*>();
		return window.probe().currentFilterTable() == &home && tabs != nullptr && tabs->count() == 1;
	};
	if (!QFileInfo::exists(QDir(EditorSettingsStore::configDirectory()).filePath(moduleName)))
		return true;
	// The card asks off the UI thread whether its file is there; the pencil
	// is enabled once the answer is in.
	QElapsedTimer waited;
	waited.start();
	while (pencil() == nullptr && waited.elapsed() < 5000)
		settleEvents();
	QAbstractButton* open = pencil();
	if (open == nullptr)
	{
		reportFailure(QStringLiteral("the module's Include card offers no way into its file"));
		return false;
	}
	open->click();
	settleEvents();
	auto* title = window.findChild<QAbstractButton*>(QStringLiteral("PhoneTitleButton"));
	bool ok = window.probe().currentFilterTable() != &home && title != nullptr && title->isEnabled()
		&& title->text() == moduleName && shoot(QStringLiteral("module"));
	if (title != nullptr)
		title->click();
	settleEvents();
	ok = atHome() && title != nullptr && !title->isEnabled() && ok;
	// The same way back on the Back key.
	open = pencil();
	QShortcut* back = nullptr;
	for (QShortcut* shortcut : window.findChildren<QShortcut*>())
	{
		if (shortcut->key() == QKeySequence(Qt::Key_Back))
			back = shortcut;
	}
	if (open == nullptr || back == nullptr)
		ok = false;
	else
	{
		open->click();
		settleEvents();
		ok = window.probe().currentFilterTable() != &home && ok;
		emit back->activated();
		settleEvents();
		ok = atHome() && ok;
	}
	if (!ok)
		reportFailure(QStringLiteral("the module was not opened from its card and left again"));
	return ok;
}

// Lists a widget of the window stacked above the open sheet. The window lays
// its docks out again first: Qt keeps a 1 px dock separator as a widget and
// raises it each time, which is how a line came to lie across a sheet
// whenever the analysis reported under it.
void reportSheetCovered(MainWindow& window, const QString& name)
{
	if (openSheet(window) == nullptr || window.layout() == nullptr)
		return;
	window.layout()->invalidate();
	window.layout()->activate();
	settleEvents();
	const QObjectList siblings = window.children();
	int top = -1;
	for (int index = 0; index < siblings.size(); ++index)
	{
		if (auto* open = qobject_cast<BottomSheet*>(siblings.at(index)); open != nullptr && open->isVisible())
			top = index;
	}
	for (int index = top + 1; top >= 0 && index < siblings.size(); ++index)
	{
		const auto* widget = qobject_cast<QWidget*>(siblings.at(index));
		if (widget == nullptr || !widget->isVisible() || widget->isWindow())
			continue;
		std::printf("PHONE_COVERED %s widget=%s#%s at %d,%d %dx%d lies over the sheet\n", qPrintable(name),
			widget->metaObject()->className(), qPrintable(widget->objectName()), widget->x(), widget->y(),
			widget->width(), widget->height());
	}
	std::fflush(stdout);
}

// What is wrong with the parameter sheet of the staged Windows plug-in, or
// nothing: every parameter has its row, a writable one with one slider and a
// read-only one with nothing to press, the sheet has one slider per writable
// parameter, and a value the host gives text for shows that text with its
// unit after a no-break space.
QString windowsSheetProblem(const BottomSheet& sheet)
{
	const QList<VstParameterSource::Parameter> parameters = PhoneShotsVst::parameters();
	const QList<QWidget*> rows = sheet.findChildren<QWidget*>(QStringLiteral("VstParameterRow"));
	auto visible = [](const auto& widgets) {
		int count = 0;
		for (const QWidget* widget : widgets)
			count += widget->isVisible() ? 1 : 0;
		return count;
	};
	int writable = 0;
	bool readOnlyListed = false;
	bool unitListed = false;
	for (const VstParameterSource::Parameter& parameter : parameters)
	{
		QWidget* row = nullptr;
		for (QWidget* candidate : rows)
		{
			const auto* name = candidate->findChild<QLabel*>(QStringLiteral("VstParameterName"));
			if (name != nullptr && name->text() == parameter.name)
				row = candidate;
		}
		if (row == nullptr)
			return QStringLiteral("the parameter sheet has no row for %1").arg(parameter.name);
		const int sliders = visible(row->findChildren<QSlider*>());
		if (parameter.writable && sliders != 1)
			return QStringLiteral("the parameter sheet shows %1 slider(s) for %2").arg(sliders).arg(parameter.name);
		if (!parameter.writable && (sliders != 0 || visible(row->findChildren<QAbstractButton*>()) != 0))
			return QStringLiteral("the parameter sheet offers controls for the read-only %1").arg(parameter.name);
		writable += parameter.writable ? 1 : 0;
		readOnlyListed = readOnlyListed || !parameter.writable;
		if (parameter.display.isEmpty())
			continue;
		const QString expected = parameter.unit.isEmpty() ? parameter.display
			: parameter.display + QChar(0x00A0) + parameter.unit;
		const auto* value = row->findChild<QLabel*>(QStringLiteral("VstParameterValue"));
		if (value == nullptr || value->text() != expected)
			return QStringLiteral("the parameter sheet shows %1 as \"%2\", not the host's \"%3\"").arg(parameter.name,
				value != nullptr ? value->text() : QString(), expected);
		unitListed = unitListed || !parameter.unit.isEmpty();
	}
	const int sliders = visible(sheet.findChildren<QSlider*>());
	if (sliders != writable)
		return QStringLiteral("the parameter sheet shows %1 sliders for %2 writable parameters").arg(sliders).arg(writable);
	if (!readOnlyListed || !unitListed)
		return QStringLiteral("the staged Windows plug-in lists no read-only parameter or no value with a unit");
	return {};
}

// The Windows plug-in's own editor in the phone's view, opened from the card:
// opening, fitted, zoomed around a knob with two fingers, a list open below the
// editor's edge, the view turned on its side, and an editor that did not open.
// Back leaves it.
template<typename Shoot>
bool shootEditorView(MainWindow& window, QWidget& card, const Shoot& shoot)
{
	auto* open = card.findChild<QAbstractButton*>(QStringLiteral("VSTCardPanelButton"));
	PreviewEditorSource* source = PhoneShotsVst::editor();
	auto view = [&]() -> VstEditorView* { return window.findChild<VstEditorView*>(); };
	if (open == nullptr || !open->isVisible() || source == nullptr)
	{
		reportFailure(QStringLiteral("the VST card of a Windows plug-in does not offer its editor"));
		return false;
	}
	open->click();
	settleEvents();
	if (view() == nullptr)
	{
		reportFailure(QStringLiteral("Open panel opened no editor view"));
		return false;
	}
	bool ok = shoot(QStringLiteral("editor_opening"));
	source->answerOpened();
	settleEvents();
	ok = shoot(QStringLiteral("editor_fitted")) && ok;
	source->showMenu(true);
	settleEvents();
	ok = shoot(QStringLiteral("editor_menu")) && ok;
	source->showMenu(false);

	const QSize upright = window.size();
	window.resize(upright.height(), upright.width());
	settleEvents();
	ok = shoot(QStringLiteral("editor_landscape")) && ok;
	window.resize(upright);
	settleEvents();

	VstEditorCanvas* canvas = window.findChild<VstEditorCanvas*>();
	static QPointingDevice* touchscreen = QTest::createTouchDevice();
	// Around the Size and Decay knobs, at the left of the picture.
	const QPoint centre = canvas->mapTo(&window, QPoint(canvas->width() / 4, canvas->height() / 2 + 6));
	const QPoint reach(16, 0);
	QTest::touchEvent(&window, touchscreen).press(0, centre - reach, &window).press(1, centre + reach, &window);
	for (int step = 1; step <= 10; ++step)
		QTest::touchEvent(&window, touchscreen).move(0, centre - reach * (1.0 + step * 0.2), &window)
			.move(1, centre + reach * (1.0 + step * 0.2), &window);
	QTest::touchEvent(&window, touchscreen).release(0, centre - reach * 3, &window).release(1, centre + reach * 3, &window);
	settleEvents();
	if (canvas->fitted())
	{
		reportFailure(QStringLiteral("two fingers did not zoom the plug-in's editor"));
		ok = false;
	}
	ok = shoot(QStringLiteral("editor_zoomed")) && ok;

	QTest::keyClick(window.windowHandle(), Qt::Key_Back);
	settleEvents();
	if (view() != nullptr || source->stops != 1)
	{
		reportFailure(QStringLiteral("Back did not close the plug-in's editor once"));
		ok = false;
	}
	open->click();
	settleEvents();
	source->answerFailed(QStringLiteral("The plug-in did not open its editor."));
	settleEvents();
	ok = view() != nullptr && shoot(QStringLiteral("editor_failed")) && ok;
	if (view() != nullptr)
		view()->dismiss();
	settleEvents();
	source->stops = 0;
	return ok;
}

// Plug-ins built for Linux and Windows: the kinds in the plug-in sheet, the
// consent to unpack their runtime, the unpacking, its storage failure, and
// the VST card of a Windows plug-in, with its parameter sheet while the
// Windows engine host has an edit session open and without one when it
// could not open. The staged plug-in plays the Windows one. Only the consent
// message when not all.
template<typename Shoot>
bool shootForeignPlugins(MainWindow& window, FilterTable& table, const Shoot& shoot, bool all)
{
	using Activity = VstPluginLibrary::Activity;
	QAbstractButton* locate = nullptr;
	QWidget* card = nullptr;
	for (QAbstractButton* button : table.findChildren<QAbstractButton*>())
	{
		for (QWidget* parent = button->parentWidget(); parent != nullptr && locate == nullptr; parent = parent->parentWidget())
		{
			if (parent->inherits("VSTCardEditor") && button->property("refActionRole").toString() == QLatin1String("browse"))
			{
				locate = button;
				card = parent;
			}
		}
	}
	if (locate == nullptr || PhoneShotsVst::library() == nullptr)
	{
		reportFailure(QStringLiteral("the VST card's Locate action was not found"));
		return false;
	}
	PhoneShotsVst::setLibrary(PhoneShotsVst::Library::Kinds);
	PhoneShotsVst::setWindowsPlugin(PhoneShotsVst::WindowsPlugin::Editable);
	settleEvents();
	bool ok = true;
	auto sheetScene = [&](const QString& scene, const std::function<void()>& before) {
		locate->click();
		settleEvents();
		if (before)
			before();
		settleEvents();
		BottomSheet* sheet = window.findChild<BottomSheet*>(QStringLiteral("VstPluginSheet"));
		const bool shot = sheet != nullptr && sheet->isVisible() && shoot(scene);
		closeSheets(window);
		return shot;
	};

	if (all)
	{
		// The card in its place on the main view.
		QScrollArea* area = owningScrollArea(&table);
		const int scrolled = area != nullptr ? area->verticalScrollBar()->value() : 0;
		auto showCard = [&]() {
			if (area != nullptr && card != nullptr)
			{
				area->ensureWidgetVisible(card, 0, 16);
				settleEvents();
			}
		};
		auto parametersAction = [&]() -> QAbstractButton* {
			if (card == nullptr)
				return nullptr;
			for (QAbstractButton* button : card->findChildren<QAbstractButton*>(QStringLiteral("VSTCardParametersButton")))
			{
				if (button->isVisible())
					return button;
			}
			return nullptr;
		};

		// With an edit session open the card offers Parameters.
		showCard();
		QAbstractButton* parameters = parametersAction();
		if (parameters == nullptr)
			reportFailure(QStringLiteral("the VST card of a Windows plug-in with an edit session offers no Parameters"));
		ok = parameters != nullptr && shoot(QStringLiteral("vstcard_windows"));

		ok = card != nullptr && shootEditorView(window, *card, shoot) && ok;
		showCard();

		// Its Parameters open the sheet with the plug-in's own text for each
		// value and the read-only level without controls.
		bool sheetShot = false;
		if (parameters != nullptr)
		{
			parameters->click();
			settleEvents();
			BottomSheet* sheet = window.findChild<BottomSheet*>(QStringLiteral("VstParameterSheet"));
			const QString problem = sheet != nullptr && sheet->isVisible() ? windowsSheetProblem(*sheet)
				: QStringLiteral("the Parameters action of a Windows plug-in opened no parameter sheet");
			if (!problem.isEmpty())
				reportFailure(problem);
			sheetShot = problem.isEmpty() && shoot(QStringLiteral("vstparams_windows"));
			closeSheets(window);
		}
		ok = sheetShot && ok;

		// The edit session could not open: the quiet line, no Parameters.
		PhoneShotsVst::setWindowsPlugin(PhoneShotsVst::WindowsPlugin::Unavailable);
		settleEvents();
		showCard();
		const bool offered = parametersAction() != nullptr;
		if (offered)
			reportFailure(QStringLiteral("the VST card offers Parameters for a Windows plug-in whose edit session could not open"));
		ok = card != nullptr && !offered && shoot(QStringLiteral("vstcard_windows_unavailable")) && ok;
		PhoneShotsVst::setWindowsPlugin(PhoneShotsVst::WindowsPlugin::Editable);
		settleEvents();
		if (area != nullptr)
			area->verticalScrollBar()->setValue(scrolled);
		settleEvents();

		ok = sheetScene(QStringLiteral("plugins_kinds"), nullptr) && ok;
	}

	// The consent message runs its own loop: a timer takes the picture and
	// answers No, which drops the import. A second report of the same state
	// must not ask again.
	int asked = 0;
	int looks = 0;
	bool consentShot = false;
	std::function<void()> answer;
	answer = [&]() {
		settleEvents();
		BottomSheet* message = nullptr;
		for (BottomSheet* sheet : window.findChildren<BottomSheet*>(QStringLiteral("PhoneMessageSheet")))
		{
			if (sheet->isVisible())
				message = sheet;
		}
		// Not up yet: look again a little later rather than leave the
		// message's loop waiting for an answer nobody gives.
		if (message == nullptr)
		{
			if (++looks < 20)
				QTimer::singleShot(300, &window, answer);
			return;
		}
		++asked;
		consentShot = shoot(QStringLiteral("plugins_consent"));
		emit PhoneShotsVst::library()->progressChanged();
		message->dismiss();
	};
	locate->click();
	settleEvents();
	PhoneShotsVst::setProgress(Activity::AwaitingConsent, 0, 426232451);
	QTimer::singleShot(900, &window, answer);
	settleEvents();
	// The No answered above dropped the import.
	const bool dropped = PhoneShotsVst::library()->progress().activity == Activity::Idle;
	closeSheets(window);
	if (!consentShot || asked != 1 || !dropped)
		reportFailure(QStringLiteral("the plug-in runtime was not asked about once (asked %1 times)").arg(asked));
	ok = consentShot && asked == 1 && dropped && ok;
	PhoneShotsVst::setProgress(Activity::Idle);

	if (all)
	{
		ok = sheetScene(QStringLiteral("plugins_unpacking"), []() {
			PhoneShotsVst::setProgress(Activity::Unpacking, 0, 426232451);
			PhoneShotsVst::setProgress(Activity::Unpacking, 170000000, 426232451);
		}) && ok;
		// The row goes away with the unpacking.
		PhoneShotsVst::setProgress(Activity::Idle);
		ok = sheetScene(QStringLiteral("plugins_storage"), []() {
			PhoneShotsVst::setProgress(Activity::Unpacking, 300000000, 426232451);
			PhoneShotsVst::failImport(
				QStringLiteral("There is not enough free storage to unpack the plug-in runtime (about 427 MB)."));
		}) && ok;
	}
	PhoneShotsVst::setProgress(Activity::Idle);
	PhoneShotsVst::setWindowsPlugin(PhoneShotsVst::WindowsPlugin::No);
	PhoneShotsVst::setLibrary(PhoneShotsVst::Library::Three);
	settleEvents();
	return ok;
}

bool renderPhoneShot(const Options& options, const QSize& size, const QString& configPath, const QString& skin,
	bool dark, const QDir& output, const QString& suffix, bool fullGallery, Manifest& manifest)
{
	// A quick look at the cards alone, while the metrics are tuned.
	fullGallery = fullGallery && !qEnvironmentVariableIsSet("PHONE_CARDS_ONLY");
	// The scenes of plug-ins alone, for work on their card, sheets and view.
	const bool pluginsOnly = fullGallery && qEnvironmentVariableIsSet("PHONE_PLUGINS_ONLY");
	fullGallery = fullGallery && !pluginsOnly;
	const bool heritage = skin == QLatin1String("heritage");
	setShotPreferences(heritage ? QStringLiteral("studio") : skin, dark, heritage);
	if (heritage)
		SkinManager::instance()->applyHeritage();
	else
		SkinManager::instance()->applySkin(skin, dark);

	MainWindow window(QDir(EditorSettingsStore::configDirectory()), nullptr);
	window.probe().suppressPreferenceWrites();
	int analysisReports = 0;
	window.probe().onAnalysisPanelUpdated([&analysisReports](double, double, double) { ++analysisReports; });
	window.resize(size);
	window.load(configPath);
	window.show();
	settleEvents();
	Q_UNUSED(options);

	FilterTable* table = window.probe().currentFilterTable();
	QScrollArea* area = owningScrollArea(table);
	if (table == nullptr || area == nullptr || table->layout() == nullptr)
	{
		reportFailure(QStringLiteral("filter list was not created for %1").arg(skin));
		return false;
	}
	const QString mode = dark ? QStringLiteral("dark") : QStringLiteral("light");
	const QString base = skin + QLatin1Char('_') + mode + suffix;
	auto shoot = [&](const QString& scene) {
		reportSheetCovered(window, base + QLatin1Char('_') + scene);
		reportSheetInset(window, base + QLatin1Char('_') + scene);
		return savePhonePicture(window.grab(), output, base + QLatin1Char('_') + scene + QStringLiteral(".png"),
			skin, mode, scene, window, *table, manifest);
	};
	auto click = [&](QAbstractButton* button) {
		if (button == nullptr)
			return false;
		button->click();
		settleEvents();
		return true;
	};

	bool ok = awaitAnalysis(analysisReports, 0) && shoot(QStringLiteral("main"));
	// The consent message's line breaks on the narrowest common phone.
	if (suffix == QLatin1String("_360x800"))
		ok = shootForeignPlugins(window, *table, shoot, false) && ok;
	if (pluginsOnly)
		ok = shootForeignPlugins(window, *table, shoot, true) && ok;
	if (fullGallery || heritage)
	{
		ok = click(window.findChild<QAbstractButton*>(QStringLiteral("PhoneOverflowButton"))) && ok;
		ok = openSheet(window) != nullptr && shoot(QStringLiteral("menu")) && ok;
		closeSheets(window);
	}
	if (fullGallery)
	{
		ok = shootModule(window, *table, shoot) && ok;
		// Unfolding the graph starts an analysis; the picture waits for it.
		const int reportsBefore = analysisReports;
		window.probe().setPhoneGraphExpanded(true);
		settleEvents();
		ok = awaitAnalysis(analysisReports, reportsBefore) && shoot(QStringLiteral("graph")) && ok;

		// A tap on the Channel field of the open graph panel.
		QComboBox* channel = nullptr;
		for (QComboBox* combo : window.findChildren<QComboBox*>())
		{
			if (combo->isVisible() && combo->accessibleName() == QLatin1String("Channel"))
				channel = combo;
		}
		if (channel != nullptr)
		{
			QMouseEvent press(QEvent::MouseButtonPress, QPointF(10, 10), channel->mapToGlobal(QPointF(10, 10)),
				Qt::LeftButton, Qt::LeftButton, Qt::NoModifier);
			QCoreApplication::sendEvent(channel, &press);
			settleEvents();
		}
		ok = channel != nullptr && openSheet(window) != nullptr && shoot(QStringLiteral("combo")) && ok;
		closeSheets(window);

		// A tap on the Res field: its values as a sheet.
		QSpinBox* resolution = nullptr;
		for (QSpinBox* spin : window.findChildren<QSpinBox*>(QStringLiteral("AnalysisFormSpin")))
		{
			if (spin->isVisible())
				resolution = spin;
		}
		if (resolution != nullptr)
		{
			QMouseEvent press(QEvent::MouseButtonPress, QPointF(10, 10), resolution->mapToGlobal(QPointF(10, 10)),
				Qt::LeftButton, Qt::LeftButton, Qt::NoModifier);
			QCoreApplication::sendEvent(resolution, &press);
			settleEvents();
		}
		ok = resolution != nullptr && openSheet(window) != nullptr && shoot(QStringLiteral("resolution")) && ok;
		closeSheets(window);
		window.probe().setPhoneGraphExpanded(false);
		settleEvents();

		// The overflow of the first card whose header is on screen.
		QAbstractButton* cardOverflow = nullptr;
		for (QToolButton* button : table->findChildren<QToolButton*>(QStringLiteral("FilterCardIconButton")))
		{
			if (!button->property("phoneOverflow").toBool() || !button->isVisible())
				continue;
			const QPoint inViewport = button->mapTo(area->viewport(), QPoint(0, 0));
			if (inViewport.y() >= 0 && inViewport.y() + button->height() <= area->viewport()->height()
				&& (cardOverflow == nullptr || inViewport.y() < cardOverflow->mapTo(area->viewport(), QPoint(0, 0)).y()))
				cardOverflow = button;
		}
		ok = click(cardOverflow) && openSheet(window) != nullptr && shoot(QStringLiteral("cardmenu")) && ok;

		// Add filter below, from that sheet: the picker runs its own event
		// loop, so the picture is taken from inside it.
		SheetRow* addBelow = nullptr;
		if (BottomSheet* cardSheet = openSheet(window))
		{
			for (SheetRow* row : cardSheet->findChildren<SheetRow*>())
			{
				if (row->text() == QLatin1String("Add filter below"))
					addBelow = row;
			}
		}
		bool pickerShot = false;
		if (addBelow != nullptr)
		{
			QTimer::singleShot(900, &window, [&]() {
				settleEvents();
				BottomSheet* picker = window.findChild<BottomSheet*>(QStringLiteral("FilterPickerSheet"));
				pickerShot = picker != nullptr && picker->isVisible() && shoot(QStringLiteral("picker"));
				// Typed text brings up the field's clear button.
				if (QLineEdit* search = pickerShot ? picker->findChild<QLineEdit*>() : nullptr)
				{
					search->setFocus(Qt::OtherFocusReason);
					search->setText(QStringLiteral("VST"));
					settleEvents();
					pickerShot = shoot(QStringLiteral("picker_search"));
				}
				if (picker != nullptr)
					picker->dismiss();
			});
			addBelow->click();
			settleEvents();
		}
		ok = pickerShot && ok;
		closeSheets(window);

		// The file sheets, opened from the menu sheet's rows.
		auto openFromMenu = [&](const QString& rowText) {
			if (!click(window.findChild<QAbstractButton*>(QStringLiteral("PhoneOverflowButton"))))
				return false;
			BottomSheet* menu = openSheet(window);
			if (menu == nullptr)
				return false;
			for (SheetRow* row : menu->findChildren<SheetRow*>())
			{
				if (row->text() == rowText)
				{
					row->click();
					settleEvents();
					return true;
				}
			}
			return false;
		};
		ok = openFromMenu(QStringLiteral("Open")) && openSheet(window) != nullptr && shoot(QStringLiteral("filesheet")) && ok;
		closeSheets(window);
		bool saveShot = false;
		QTimer::singleShot(900, &window, [&]() {
			settleEvents();
			BottomSheet* sheet = window.findChild<BottomSheet*>(QStringLiteral("PhoneSaveAsSheet"));
			saveShot = sheet != nullptr && sheet->isVisible() && shoot(QStringLiteral("saveas"));
			if (sheet != nullptr)
				sheet->dismiss();
		});
		openFromMenu(QStringLiteral("Save as..."));
		ok = saveShot && ok;
		closeSheets(window);

		// The app updating itself: the menu button's dot and the menu row
		// while an update waits, then the update sheet in each state.
		if (fullGallery)
		{
			PhoneShotsUpdates* updates = PhoneShotsUpdates::stageForGallery();
			updates->stage(AppUpdates::State::Available);
			settleEvents();
			ok = shoot(QStringLiteral("main_update")) && ok;
			bool menuShot = false;
			if (click(window.findChild<QAbstractButton*>(QStringLiteral("PhoneOverflowButton"))) && openSheet(window) != nullptr)
				menuShot = shoot(QStringLiteral("menu_update"));
			ok = menuShot && ok;
			closeSheets(window);
			// Found by name, so a run in another language opens it too.
			bool sheetOpen = false;
			if (click(window.findChild<QAbstractButton*>(QStringLiteral("PhoneOverflowButton"))))
			{
				BottomSheet* menu = openSheet(window);
				if (SheetRow* row = menu != nullptr ? menu->findChild<SheetRow*>(QStringLiteral("PhoneMenuUpdatesRow")) : nullptr)
				{
					row->click();
					settleEvents();
					sheetOpen = true;
				}
			}
			BottomSheet* updateSheet = window.findChild<BottomSheet*>(QStringLiteral("PhoneUpdateSheet"));
			sheetOpen = sheetOpen && updateSheet != nullptr && updateSheet->isVisible();
			const std::pair<AppUpdates::State, const char*> scenes[] = {
				{ AppUpdates::State::UpToDate, "updates_uptodate" }, { AppUpdates::State::Available, "updates_available" },
				{ AppUpdates::State::Downloading, "updates_downloading" }, { AppUpdates::State::Ready, "updates_ready" },
				{ AppUpdates::State::NeedsPermission, "updates_permission" }, { AppUpdates::State::Failed, "updates_failed" },
			};
			for (const auto& [state, scene] : scenes)
			{
				updates->stage(state);
				settleEvents();
				ok = sheetOpen && shoot(QString::fromLatin1(scene)) && ok;
			}
			if (!sheetOpen)
				reportFailure(QStringLiteral("the update sheet did not open from the menu"));
			closeSheets(window);
			updates->stage(AppUpdates::State::UpToDate);
			settleEvents();
		}

		// The VST card's sheets, opened from its own actions.
		auto findVstButton = [&](const QString& objectName, const QString& role) -> QAbstractButton* {
			for (QAbstractButton* button : table->findChildren<QAbstractButton*>())
			{
				bool inVstCard = false;
				for (QWidget* parent = button->parentWidget(); parent != nullptr && !inVstCard; parent = parent->parentWidget())
					inVstCard = parent->inherits("VSTCardEditor");
				if (inVstCard && (objectName.isEmpty() || button->objectName() == objectName)
					&& (role.isEmpty() || button->property("refActionRole").toString() == role))
					return button;
			}
			return nullptr;
		};
		auto vstScene = [&](QAbstractButton* button, const QString& sheetName, const QString& scene,
			const std::function<void()>& before) {
			if (button == nullptr)
				return false;
			button->click();
			settleEvents();
			if (before)
				before();
			settleEvents();
			BottomSheet* sheet = window.findChild<BottomSheet*>(sheetName);
			const bool shot = sheet != nullptr && sheet->isVisible() && shoot(scene);
			closeSheets(window);
			return shot;
		};
		QAbstractButton* parameters = findVstButton(QStringLiteral("VSTCardParametersButton"), QString());
		ok = vstScene(parameters, QStringLiteral("VstParameterSheet"), QStringLiteral("vstparams"), nullptr) && ok;
		if (skin == QLatin1String("studio") && dark && suffix.isEmpty())
		{
			PhoneShotsVst::setParameterCount(40);
			ok = vstScene(parameters, QStringLiteral("VstParameterSheet"), QStringLiteral("vstparams_many"), nullptr) && ok;
			ok = vstScene(parameters, QStringLiteral("VstParameterSheet"), QStringLiteral("vstparams_many_search"), [&]() {
				if (QLineEdit* filter = window.findChild<QLineEdit*>(QStringLiteral("VstParameterFilter")))
				{
					filter->setFocus(Qt::OtherFocusReason);
					filter->setText(QStringLiteral("level"));
				}
			}) && ok;
			PhoneShotsVst::setParameterCount(6);
		}
		QAbstractButton* locate = findVstButton(QString(), QStringLiteral("browse"));
		PhoneShotsVst::setLibrary(PhoneShotsVst::Library::Three);
		ok = vstScene(locate, QStringLiteral("VstPluginSheet"), QStringLiteral("plugins"), nullptr) && ok;
		PhoneShotsVst::setLibrary(PhoneShotsVst::Library::Empty);
		ok = vstScene(locate, QStringLiteral("VstPluginSheet"), QStringLiteral("plugins_empty"), nullptr) && ok;
		// The system file picker cannot run headless; the import it would
		// start is handed to the library directly, which then fails.
		PhoneShotsVst::setLibrary(PhoneShotsVst::Library::FailingImport);
		ok = vstScene(locate, QStringLiteral("VstPluginSheet"), QStringLiteral("plugins_error"), []() {
			PhoneShotsVst::library()->importFrom(QUrl::fromLocalFile(QStringLiteral("/sdcard/Download/notes.pdf")));
		}) && ok;
		ok = shootForeignPlugins(window, *table, shoot, true) && ok;
		PhoneShotsVst::setLibrary(PhoneShotsVst::Library::Three);

		// Every card closed, so the summaries show.
		const QList<QToolButton*> buttons = table->findChildren<QToolButton*>(QStringLiteral("FilterCardIconButton"));
		QList<QToolButton*> folded;
		for (QToolButton* button : buttons)
		{
			if (button->property("phoneExpand").toBool() && button->property("expanded").toBool() && button->isVisible())
			{
				button->click();
				folded.append(button);
			}
		}
		settleEvents();
		area->verticalScrollBar()->setValue(0);
		settleEvents();
		ok = shoot(QStringLiteral("closed")) && ok;
		for (QToolButton* button : folded)
			button->click();
		settleEvents();

		// Unsaved changes, asked when the window closes: Instant mode is off
		// in these pictures, so an edit leaves the document unsaved.
		if (!table->documentItems().isEmpty())
			table->setLineText(table->documentItems().value(2), QStringLiteral("# Living room preset - retuned"));
		settleEvents();
		bool messageShot = false;
		QTimer::singleShot(900, &window, [&]() {
			settleEvents();
			BottomSheet* sheet = window.findChild<BottomSheet*>(QStringLiteral("PhoneMessageSheet"));
			messageShot = sheet != nullptr && sheet->isVisible() && shoot(QStringLiteral("message"));
			if (sheet != nullptr)
				sheet->dismiss();
		});
		window.close();
		settleEvents();
		ok = messageShot && ok;
		// The cards picture shows the sample as written.
		if (table->canUndo())
			table->undo();
		settleEvents();
	}
	ok = renderCardsPicture(window, *table, *area, output, base + QStringLiteral("_cards.png"), skin, mode, manifest) && ok;
	window.hide();
	settleEvents();
	return ok;
}

// The app bar with its banner in each of the seven processing states, one
// picture under the other.
bool renderStates(const QString& configPath, const QString& skin, const QDir& output, Manifest& manifest)
{
	setShotPreferences(skin, true, false);
	SkinManager::instance()->applySkin(skin, true);
	MainWindow window(QDir(EditorSettingsStore::configDirectory()), nullptr);
	window.probe().suppressPreferenceWrites();
	window.resize(412, 915);
	window.load(configPath);
	window.show();
	settleEvents();
	auto* control = dynamic_cast<PreviewProcessingControl*>(window.probe().processingControl());
	FilterTable* table = window.probe().currentFilterTable();
	if (control == nullptr || window.menuWidget() == nullptr || table == nullptr)
		return false;
	using State = ProcessingControl::State;
	const QList<QPair<State, QString>> states = {
		{ State::Off, QString() }, { State::ShizukuMissing, QString() }, { State::ShizukuNotRunning, QString() },
		{ State::ShizukuPermissionNeeded, QString() }, { State::Starting, QString() }, { State::On, QString() },
		{ State::Failed, QStringLiteral("The audio policy was refused (error -38).\nregisterAudioPolicy returned -38") }
	};
	QList<QPixmap> pictures;
	for (const auto& state : states)
	{
		control->setState(state.first, state.second);
		settleEvents();
		reportTall(window, QStringLiteral("%1_dark_states_%2").arg(skin).arg(pictures.size()), skin);
		pictures.append(window.menuWidget()->grab());
	}
	const qreal ratio = pictures.first().devicePixelRatio();
	const int gap = qRound(8 * ratio);
	int height = 0;
	int width = 0;
	for (const QPixmap& picture : pictures)
	{
		height += picture.height() + gap;
		width = qMax(width, picture.width());
	}
	QPixmap stack(width, height - gap);
	stack.fill(QColor(SkinManager::instance()->tokens().background));
	QPainter painter(&stack);
	int y = 0;
	for (const QPixmap& picture : pictures)
	{
		QPixmap plain = picture;
		plain.setDevicePixelRatio(1.0);
		painter.drawPixmap(0, y, plain);
		y += picture.height() + gap;
	}
	painter.end();
	const bool ok = savePhonePicture(stack, output, skin + QStringLiteral("_dark_states.png"), skin,
		QStringLiteral("dark"), QStringLiteral("states"), window, *table, manifest);
	window.hide();
	settleEvents();
	return ok;
}

// Home saved under another name: the Editor moves to that file (what Save as
// does on the desktop), the app bar names it with the way back, and going up
// opens config.txt again and closes the copy. It runs last: it leaves a
// second file in the sample's folder.
bool checkSaveAsFromHome(const QString& configPath)
{
	setShotPreferences(QStringLiteral("studio"), true, false);
	SkinManager::instance()->applySkin(QStringLiteral("studio"), true);
	MainWindow window(QDir(EditorSettingsStore::configDirectory()), nullptr);
	window.probe().suppressPreferenceWrites();
	window.resize(412, 915);
	window.load(configPath);
	window.show();
	settleEvents();
	auto* title = window.findChild<QAbstractButton*>(QStringLiteral("PhoneTitleButton"));
	const QTabWidget* tabs = window.findChild<QTabWidget*>();
	QAction* saveAs = window.findChild<QAction*>(QStringLiteral("actionSaveAs"));
	const QString copyName = QStringLiteral("kept-copy.txt");
	bool ok = title != nullptr && tabs != nullptr && saveAs != nullptr && !title->isEnabled();
	if (ok)
	{
		// The Save as sheet runs its own loop: a timer types the name and
		// presses Save, the sheet's first row.
		QTimer::singleShot(900, &window, [&]() {
			settleEvents();
			BottomSheet* sheet = window.findChild<BottomSheet*>(QStringLiteral("PhoneSaveAsSheet"));
			if (sheet == nullptr)
				return;
			auto* name = sheet->findChild<QLineEdit*>(QStringLiteral("PhoneSaveName"));
			const QList<SheetRow*> rows = sheet->findChildren<SheetRow*>();
			if (name == nullptr || rows.isEmpty())
			{
				sheet->dismiss();
				return;
			}
			name->setText(copyName);
			rows.first()->click();
		});
		saveAs->trigger();
		settleEvents();
		ok = title->isEnabled() && title->text() == copyName && tabs->count() == 1;
		title->click();
		settleEvents();
		const FilterTable* table = window.probe().currentFilterTable();
		ok = ok && !title->isEnabled() && tabs->count() == 1 && table != nullptr
			&& DocumentPaths::sameFile(table->getConfigPath(), configPath);
	}
	if (!ok)
		reportFailure(QStringLiteral("home saved under another name did not lead back to config.txt"));
	window.hide();
	settleEvents();
	return ok;
}
}

int run(const QStringList& arguments)
{
	Options options;
	if (!parseOptions(arguments, options))
	{
		usage();
		return 2;
	}

	// Before any skin is applied and any window built: the phone sheet rides
	// on the skin's style sheet, and the window builds its shell once.
	PhoneLayout::setPreviewActive(options.phoneShell);
	// A screen described as Android's (logical DPI 72, preview/android-screen.json)
	// gets the device's point-size fix.
	if (const QScreen* screen = QGuiApplication::primaryScreen();
		screen != nullptr && qRound(screen->logicalDotsPerInchY()) != 96)
		PointSizeDpi::install(*static_cast<QApplication*>(QCoreApplication::instance()));

	QTemporaryDir temporary;
	if (!temporary.isValid())
	{
		std::fprintf(stderr, "phone shots: cannot create temporary settings directory\n");
		return 1;
	}
	EditorSettingsStore::setTemporaryRoot(temporary.path());
	qputenv("XDG_CONFIG_HOME", QFile::encodeName(QDir(temporary.path()).filePath(QStringLiteral("xdg-config"))));
	qputenv("XDG_DATA_HOME", QFile::encodeName(QDir(temporary.path()).filePath(QStringLiteral("xdg-data"))));

	QDir output(QDir::cleanPath(options.outputDirectory));
	if (!output.mkpath(QStringLiteral(".")))
	{
		std::fprintf(stderr, "phone shots: cannot create output directory: %s\n", qPrintable(output.path()));
		return 1;
	}

	QString configPath = options.config;
	if (configPath.isEmpty())
	{
		// The phone's sample is home (config.txt), so the app bar shows what
		// a phone shows there; the desktop pictures keep their file name.
		const QDir configFolder(EditorSettingsStore::configDirectory());
		configPath = configFolder.filePath(options.phoneShell ? QStringLiteral("config.txt")
			: QStringLiteral("phone-shots.txt"));
		QString stagedVst;
		if (options.phoneShell)
		{
			// A stand-in plug-in file, so the card's reference resolves.
			const QDir plugins(QDir(EditorSettingsStore::configDirectory()).filePath(QStringLiteral("VSTPlugins")));
			stagedVst = plugins.filePath(QStringLiteral("RoomReverb.vst3"));
			QFile stand(stagedVst);
			if (plugins.mkpath(QStringLiteral(".")) && stand.open(QIODevice::WriteOnly | QIODevice::Truncate))
			{
				stand.write("preview");
				PhoneShotsVst::setStaged(true, stagedVst);
			}
			else
				stagedVst.clear();
		}
		if (!writeDefaultConfiguration(configPath, stagedVst, options.phoneShell)
			|| (options.phoneShell && !writeModule(configFolder.filePath(moduleName))))
		{
			std::fprintf(stderr, "phone shots: cannot write default configuration\n");
			return 1;
		}
	}
	else
	{
		configPath = QFileInfo(configPath).absoluteFilePath();
		QFile config(configPath);
		if (!QFileInfo(config).isFile() || !config.open(QIODevice::ReadOnly))
		{
			std::fprintf(stderr, "phone shots: cannot read configuration: %s\n", qPrintable(configPath));
			return 1;
		}
	}

	QLocale::setDefault(QLocale(options.language));
	QTranslator qtTranslator;
	QTranslator editorTranslator;
	if (qtTranslator.load(QLocale(), QStringLiteral("qtbase"), QStringLiteral("_"), QStringLiteral(":/translations")))
		qApp->installTranslator(&qtTranslator);
	if (editorTranslator.load(QLocale(), QStringLiteral("Editor"), QStringLiteral("_"), QStringLiteral(":/translations")))
		qApp->installTranslator(&editorTranslator);
	qApp->setStyle(new CustomStyle(QStyleFactory::create(QStringLiteral("Fusion"))));
	SkinThemeData::registerBundledFonts(true);
	SpinBoxEditFieldFix::installIfAffected(*qApp);

	bool succeeded = true;
	if (options.phoneShell)
	{
		// Before any window exists: the shell reads the updater once.
		PhoneShotsUpdates::stageForGallery();
		Manifest manifest;
		for (const QString& skin : options.skins)
		{
			if (skin == QLatin1String("heritage"))
			{
				succeeded = renderPhoneShot(options, options.size, configPath, skin, false, output, QString(), false,
					manifest) && succeeded;
				continue;
			}
			for (const bool dark : { true, false })
				succeeded = renderPhoneShot(options, options.size, configPath, skin, dark, output, QString(), true,
					manifest) && succeeded;
			succeeded = renderStates(configPath, skin, output, manifest) && succeeded;
		}
		// The sheets over a stand-in for Android's navigation bar, once.
		if (options.bottomInset > 0 && options.skins.contains(QStringLiteral("studio")))
		{
			PhoneLayout::setPreviewBottomInset(options.bottomInset);
			succeeded = renderPhoneShot(options, options.size, configPath, QStringLiteral("studio"), true, output,
				QStringLiteral("_inset%1").arg(options.bottomInset), true, manifest) && succeeded;
			PhoneLayout::setPreviewBottomInset(0);
		}
		// The narrowest common phone, once.
		if (options.skins.contains(QStringLiteral("studio")))
			succeeded = renderPhoneShot(options, QSize(360, 800), configPath, QStringLiteral("studio"), true, output,
				QStringLiteral("_360x800"), false, manifest) && succeeded;
		// The tool's own sample is home; a configuration given on the command
		// line is wherever it is.
		if (options.config.isEmpty())
			succeeded = checkSaveAsFromHome(configPath) && succeeded;
		QFile manifestFile(output.filePath(QStringLiteral("shots.json")));
		succeeded = manifestFile.open(QIODevice::WriteOnly | QIODevice::Truncate)
			&& manifestFile.write(QJsonDocument(manifest.entries).toJson()) > 0 && succeeded;
		return succeeded ? 0 : 1;
	}
	for (const QString& skin : options.skins)
	{
		if (skin == QLatin1String("heritage"))
			succeeded = renderShot(options, configPath, skin, false, output) && succeeded;
		else
		{
			for (const bool dark : { true, false })
				succeeded = renderShot(options, configPath, skin, dark, output) && succeeded;
		}
	}
	return succeeded ? 0 : 1;
}
}
