/*
    This file is part of EqualizerAPO-XT, a system-wide equalizer.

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

#include "MultiConvolutionCardEditor.h"

#include <algorithm>

#include <QInputDialog>
#include <QToolButton>
#include <QVBoxLayout>

#include "Editor/FilterTable.h"
#include "Editor/SkinManager.h"
#include "Editor/skins/ISkin.h"
#include "Editor/widgets/ButtonName.h"
#include "Editor/widgets/routing/CopyRoutingAdapter.h"
#include "Editor/widgets/routing/IRoutingRenderer.h"
#include "Editor/widgets/routing/MultiConvolutionRoutingAdapter.h"
#include "Editor/widgets/routing/RoutingSectionHead.h"
#include "Editor/widgets/routing/RoutingViewScroll.h"
#include "FileReferenceController.h"

MultiConvolutionCardEditor::MultiConvolutionCardEditor(FilterTable* filterTable,
	const std::vector<MultiConvolutionCommand::Mapping>& mappings,
	const QString& path, QWidget* parent)
	: IFilterGUI(parent), mappings(mappings)
{
	setObjectName(QStringLiteral("MultiConvolutionCardEditor"));
	setProperty("cardRole", QStringLiteral("root"));
	setAttribute(Qt::WA_StyledBackground, true);
	buildConvolutionReadout(impulse, this, filterTable, ReferenceCardKind::MultiConvolution, path,
		[this]() { updateFileInfo(); });
	rowBody.reference = impulse.view;

	QVBoxLayout* layout = new QVBoxLayout(this);
	layout->setContentsMargins(0, 0, 0, 0);
	layout->setSpacing(6);
	layout->addWidget(impulse.view);

	// The channel mapping rides under the file reference: the section head
	// with the fold toggle and the virtual-output entry point, then the
	// active skin's routing view. Folded, the head says the mapping in one
	// line (RoutingSectionHead).
	mappingArea = new QWidget(this);
	mappingArea->setObjectName(QStringLiteral("MultiConvolutionMappingArea"));
	QVBoxLayout* mappingLayout = new QVBoxLayout(mappingArea);
	mappingLayout->setContentsMargins(4, 0, 4, 2);
	mappingLayout->setSpacing(4);

	routingHead = new RoutingSectionHead(tr("Channel mapping"),
		QStringLiteral("MultiConvolutionMappingCaption"), mappingArea);
	connect(routingHead, &RoutingSectionHead::foldChosen, this, [this](bool) {
		routingFoldChosen = true;
	});

	addChannelButton = new QToolButton(routingHead);
	addChannelButton->setObjectName(QStringLiteral("FilterCardIconButton"));
	addChannelButton->setText(QStringLiteral("+"));
	addChannelButton->setToolTip(tr("Add an output channel (a new name creates a virtual channel)"));
	nameButtonByToolTip(addChannelButton);
	connect(addChannelButton, &QToolButton::clicked, this, &MultiConvolutionCardEditor::addOutputChannel);
	routingHead->addOpenControl(addChannelButton);
	mappingLayout->addWidget(routingHead);

	routingLayout = new QVBoxLayout();
	routingLayout->setContentsMargins(0, 0, 0, 0);
	mappingLayout->addLayout(routingLayout);
	layout->addWidget(mappingArea);

	// Let the active skin decorate this body. It shares the convolution row type
	// so a skin that styles convolution cards covers this one too.
	CommandRowInfo rowInfo;
	rowInfo.type = filterCardKindType(FilterCardKind::Convolution);
	rowInfo.command = QStringLiteral("multiconvolution");
	SkinManager::instance()->prepareCommandRow(rowInfo, nullptr, nullptr, this);

	updateFileInfo();
}

void MultiConvolutionCardEditor::store(QString& command, QString& parameters)
{
	command = QStringLiteral("MultiConvolution");

	MultiConvolutionCommand cmd;
	cmd.mappings = mappings;
	cmd.path = impulse.reference->writtenPath().toStdWString();
	parameters = QString::fromStdWString(cmd.serialize());
}

void MultiConvolutionCardEditor::setChannelFlow(const ChannelFlowAtLine& flow)
{
	if (hasChannelFlow && rowChannels == flow.namesInScope)
		return;
	hasChannelFlow = true;
	rowChannels = flow.namesInScope;
	rebuildRoutingView();
}

void MultiConvolutionCardEditor::setDeviceSampleRate(unsigned)
{
	// The readout asks the table for the rate.
	updateFileInfo();
}

void MultiConvolutionCardEditor::loadPreferences(const QVariantMap& prefs)
{
	const QString key = QStringLiteral("routingFolded");
	if (!prefs.contains(key))
		return;
	routingFoldChosen = true;
	routingHead->setFolded(prefs.value(key).toBool());
}

void MultiConvolutionCardEditor::storePreferences(QVariantMap& prefs)
{
	if (routingFoldChosen)
		prefs.insert(QStringLiteral("routingFolded"), routingHead->isFolded());
}

void MultiConvolutionCardEditor::updateRoutingSummary()
{
	// The mapping as the routing view shows it: a simple-form line ("every
	// channel of the file") is written out channel by channel, so the folded
	// section says which channels that is.
	routingHead->setSummary(CopyRoutingAdapter::serialize(
		MultiConvolutionRoutingAdapter::toAssignments(mappings, fileChannelCount)));
}

void MultiConvolutionCardEditor::routingEdited()
{
	if (routingView == nullptr)
		return;

	std::vector<MultiConvolutionCommand::Mapping> edited = MultiConvolutionRoutingAdapter::toMappings(routingView->assignments());
	if (edited.empty())
	{
		// Removing the last connection would leave a line the grammar cannot
		// round-trip (a bare path). Keep the previous mapping and rebuild the
		// view from it instead of persisting the empty state.
		rebuildRoutingView();
		return;
	}

	mappings = std::move(edited);
	updateRoutingSummary();
	emit updateModel();
}

void MultiConvolutionCardEditor::addOutputChannel()
{
	bool accepted = false;
	const QString name = QInputDialog::getText(this, tr("Add output channel"),
			tr("Channel name (an unknown name creates a virtual channel):"),
			QLineEdit::Normal, QString(), &accepted).trimmed();
	if (!accepted || name.isEmpty() || name.contains(QLatin1Char(' ')))
		return;

	const std::wstring channel = name.toStdWString();
	auto alreadyThere = [&channel](const std::vector<std::wstring>& list) {
		return std::find(list.begin(), list.end(), channel) != list.end();
	};
	if (!alreadyThere(rowChannels) && !alreadyThere(extraTargets))
		extraTargets.push_back(channel);
	rebuildRoutingView();
}

void MultiConvolutionCardEditor::rebuildRoutingView()
{
	// The old widgets may be the signal sender that led here (routingEdited),
	// so they cannot be deleted synchronously; detaching and hiding them keeps
	// them out of layout and paint until deleteLater lands.
	if (routingScroll != nullptr)
	{
		routingLayout->removeWidget(routingScroll);
		routingScroll->hide();
		routingView->hide();
		// The view is the scroll's child and goes with it.
		routingScroll->deleteLater();
		routingScroll = nullptr;
		routingView = nullptr;
	}

	IRoutingRenderer* renderer = SkinManager::instance()->routingRenderer();

	// Without a readable file the mapping cannot be edited: the view could not
	// know what the simple form ("every channel") expands to, and an edit
	// would persist a wrong expansion. The whole block hides rather than
	// explaining itself in loose text: the reference view's status grammar
	// (missing / unsupported / unreadable) already carries the why, and the
	// mapping state survives untouched for when a file arrives.
	const bool editable = renderer != nullptr && fileChannelCount > 0;
	if (mappingArea != nullptr)
		mappingArea->setVisible(editable);
	if (!editable)
		return;

	std::vector<Assignment> assignments = MultiConvolutionRoutingAdapter::toAssignments(mappings, fileChannelCount);

	// The output side: channels in scope at this row plus the virtual outputs
	// added in this session (the seeded rows with empty sums never reach the
	// config line).
	std::vector<std::wstring> targets = rowChannels;
	for (const std::wstring& extra : extraTargets)
		if (std::find(targets.begin(), targets.end(), extra) == targets.end())
			targets.push_back(extra);

	RoutingPortModel portModel;
	portModel.fixedSources = MultiConvolutionRoutingAdapter::sourcePorts(fileChannelCount, mappings);
	// The device's channels, not targets: the session's added outputs are
	// exactly the virtual ones.
	if (impulse.filterTable != nullptr)
		portModel.deviceChannels = impulse.filterTable->getChannelNames();

	routingView = renderer->create(assignments, targets, portModel, this,
		SkinManager::instance()->tokens());
	// A board wider than the card (a Rack or Matrix grid over a file with
	// many channels) scrolls sideways under the file reference, which stays
	// where it is.
	routingScroll = new RoutingViewScroll(routingView, mappingArea);
	routingLayout->addWidget(routingScroll);
	connect(routingView, &RoutingView::routingChanged, this, &MultiConvolutionCardEditor::routingEdited);
	// The new board takes the section's fold state.
	routingHead->setBody(routingScroll);
	updateRoutingSummary();
}

void MultiConvolutionCardEditor::updateFileInfo()
{
	fileChannelCount = 0;
	updateConvolutionReadout(impulse,
		[this](ReferenceCardState& state, int channels) {
			// The channel count doubles as the routing view's source-port
			// list: every file channel becomes a mappable input.
			state.readout << tr("%1 ch").arg(channels);
			fileChannelCount = channels;
		},
		[this](ReferenceCardState& state) {
			// A mapping that references a channel the file does not have
			// contributes silence; surface it before the user wonders why
			// an ear stays quiet.
			unsigned highest = 0;
			bool any = false;
			for (const MultiConvolutionCommand::Mapping& mapping : mappings)
				for (const MultiConvolutionCommand::IrChannelRef& ref : mapping.irChannels)
				{
					highest = std::max(highest, ref.channel);
					any = true;
				}
			if (any && (int)highest >= fileChannelCount)
			{
				state.statusText = tr("Mapping references channel %1, but the file has %2 channels").arg(highest).arg(fileChannelCount);
				state.statusSeverity = ReferenceCardState::Severity::Warning;
			}
		},
		[this]() { rebuildRoutingView(); });
}

#include "CardCreators.h"

IFilterGUI* CardEditors::createMultiConvolution(FilterTable* filterTable, const QString& command, const QString& parameters)
{
	// MultiConvolutionCommand owns the line grammar (mapping and simple forms);
	// the card hosts the mapping in the skin's routing view. Text the parser
	// rejects falls through rather than opening a card with no path, which the
	// first interaction would write back over what the author had.
	//
	// The empty line is the exception: the Insert menu drops a bare
	// "MultiConvolution:" template and the parser rejects it (it wants both a
	// target and a path), but there is nothing to lose yet and an empty card is
	// exactly what the user asked for. The legacy reader claims that line
	// for the same reason.
	MultiConvolutionCommand cmd;
	if (!MultiConvolutionCommand::parse(command.trimmed().toStdWString(), parameters.toStdWString(), cmd)
		&& !parameters.trimmed().isEmpty())
		return nullptr;
	return new MultiConvolutionCardEditor(filterTable, cmd.mappings, QString::fromStdWString(cmd.path));
}
