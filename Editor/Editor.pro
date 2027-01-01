#-------------------------------------------------
#
# Project created by QtCreator 2014-10-21T22:44:17
#
#-------------------------------------------------

QT       += core gui
# QGuiApplicationPrivate::qtGuiThreadPool (helpers/PluginLoadQueue.cpp).
win32: QT += gui-private

greaterThan(QT_MAJOR_VERSION, 4): QT += widgets

TARGET = Editor
TEMPLATE = app

# Object files mirror the source tree. Without this, qmake drops every object
# into one directory by basename, so any two sources that ever share a name
# collide (last one wins at link time).
#
# no_batch is load-bearing, not an optimisation choice: nmake's batch
# inference rules cannot follow the mirrored object directories, so a batch
# Makefile lists objects under release\...\ that no rule ever builds
# (LNK1181). It was silently in effect for as long as the tree carried the
# duplicate velvet/Processor.cpp vs SubwooferRoutingCore/src/Processor.cpp
# basenames - qmake forces no_batch (with a warning) on any duplicate - and
# renaming that pair away removed the accidental trigger, so declare it.
CONFIG += object_parallel_to_source no_batch

PRECOMPILED_HEADER = stable.h
QMAKE_CXXFLAGS_WARN_ON -= -w34100
win32: QMAKE_CXXFLAGS_RELEASE += /O2

DEFINES += _UNICODE
DEFINES += MUP_USE_WIDE_STRING
DEFINES += NOMINMAX

SOURCES += main.cpp\
	EditorGates.cpp \
	EditorGateArguments.cpp \
	gallery/GalleryInterfaceMenuTest.cpp \
	../services/logging/Logging.cpp \
	../text/WideString.cpp \
	../text/TextFile.cpp \
	../platform/windows/TextEncoding.cpp \
	../platform/windows/Win32Error.cpp \
	../parser/NumericText.cpp \
	../services/registry/WindowsRegistry.cpp \
	../services/registry/RegistryTransaction.cpp \
	../services/registry/RegistrySettings.cpp \
	../platform/windows/WindowsVersion.cpp \
	../services/install/ComSelfRegistration.cpp \
	../platform/windows/ProcessCommandLine.cpp \
	../platform/windows/ShellLink.cpp \
	../platform/windows/ShellContextMenu.cpp \
	../platform/windows/GuidText.cpp \
	../services/security/AudioEngineAccess.cpp \
	../services/diagnostics/InstallDiagnostics.cpp \
	../services/windows/AudioEngineRestart.cpp \
	../services/windows/EngineOptionChange.cpp \
	../services/windows/WindowsService.cpp \
	../services/install/ApoRegistration.cpp \
	../services/install/VcRuntime.cpp \
	../services/shell/StartMenuShortcuts.cpp \
	../services/audio/AudioFormatProbe.cpp \
	../services/update/UpdateSession.cpp \
	../services/update/VelopackBootstrap.cpp \
	../services/update/UpdateLeftovers.cpp \
	../parser/LogicalOperators.cpp \
	IFilterGUIFactory.cpp \
	FilterGUIFactoryRegistry.cpp \
	IFilterGUI.cpp \
	guis/PreampFilterGUI.cpp \
	guis/PreampFilterGUIFactory.cpp \
	guis/CommentFilterGUIFactory.cpp \
	guis/CommentFilterGUI.cpp \
	FilterTable.cpp \
	FilterTableParts/FilterTable.Clipboard.cpp \
	FilterTableParts/FilterTable.DragDrop.cpp \
	FilterTableParts/FilterTable.Events.cpp \
	FilterTableParts/FilterTable.Model.cpp \
	FilterTableParts/FilterTable.Mouse.cpp \
	../filters/PreampCommand.cpp \
	../filters/PreampFilter.cpp \
	../filters/PreampFilterFactory.cpp \
	../runtime/ipc/SendRing.cpp \
	../runtime/ipc/SendResampler.cpp \
	../runtime/ipc/EngineBeacon.cpp \
	../runtime/ipc/TailBeacon.cpp \
	../runtime/ipc/SpatialBeacon.cpp \
	../runtime/ipc/SendRingWin32.cpp \
	../spatial/SpeakerLayout.cpp \
	../spatial/VbapTable.cpp \
	../spatial/LowFrequencyNormalizer.cpp \
	../spatial/ObjectFeed.cpp \
	../spatial/ObjectMetadata.cpp \
	../spatial/ObjectMixer.cpp \
	../spatial/ObjectCapture.cpp \
	../runtime/memory/AlignedMemory.cpp \
	../runtime/concurrency/ParallelExecutor.cpp \
	../runtime/concurrency/RealtimeFanOut.cpp \
	../platform/windows/CpuTopology.cpp \
	../runtime/concurrency/CorePlacement.cpp \
	../services/power/ProcessorPowerPolicy.cpp \
	../services/power/ProcessorFloor.cpp \
	FilterTableRow.cpp \
	FilterTemplate.cpp \
	guis/DeviceFilterGUI.cpp \
	guis/DeviceFilterGUIFactory.cpp \
	../devices/DeviceAPOInfo.cpp \
	../devices/DeviceAPOInfo.Change.cpp \
	../devices/DeviceUninstallSweep.cpp \
	../devices/ApoRuntimeFacts.cpp \
	../devices/HostAutoStart.cpp \
	../devices/ResidentHostLauncher.cpp \
	../devices/ReceiverEndpoints.cpp \
	../asio/HostLaunch.cpp \
	../devices/EndpointProbe.cpp \
	../devices/DeviceInstallReport.cpp \
	../devices/DevicePlan.cpp \
	../devices/DeviceTestPlan.cpp \
	../devices/DeviceTestRun.cpp \
	../devices/DeviceTestReceiver.cpp \
	../devices/ReportedOperation.cpp \
	guis/DeviceFilterGUIDialog.cpp \
	../filters/DeviceCommand.cpp \
	../filters/DeviceFilterFactory.cpp \
	guis/ChannelFilterGUIDialog.cpp \
	guis/ChannelFilterGUI.cpp \
	guis/ChannelFilterGUIFactory.cpp \
	guis/BiQuadFilterGUI.cpp \
	guis/BiQuadWidthConversion.cpp \
	../filters/BiQuad.cpp \
	../filters/BiQuadCommand.cpp \
	../filters/BiQuadFilter.cpp \
	../filters/BiQuadFilterFactory.cpp \
	guis/BiQuadFilterGUIFactory.cpp \
	guis/CopyFilterGUIFactory.cpp \
	guis/CopyFilterGUI.cpp \
	guis/CopyFilterGUIConnectionItem.cpp \
	guis/CopyFilterGUIChannelItem.cpp \
	../filters/CopyCommand.cpp \
	../filters/CopyFilter.cpp \
	../filters/CopyFilterFactory.cpp \
	../filters/SendCommand.cpp \
	../filters/SendFilter.cpp \
	../filters/SendFilterFactory.cpp \
	../filters/SpatialObjectsCommand.cpp \
	../filters/SpatialObjectsFilter.cpp \
	../filters/SpatialObjectsFilterFactory.cpp \
	../filters/SendLink.cpp \
	../filters/DitherCommand.cpp \
	../filters/DitherFilter.cpp \
	../filters/DynamicsCommand.cpp \
	../filters/DynamicsFilter.cpp \
	../filters/DitherFilterFactory.cpp \
	../filters/dither/AirwindowsDither.cpp \
	../filters/dither/DitherKernels.cpp \
	../engine/IFilter.cpp \
	guis/CopyFilterGUIScene.cpp \
	guis/CopyFilterGUIForm.cpp \
	guis/CopyFilterGUIRow.cpp \
	helpers/GUIChannelHelper.cpp \
	../audio/ChannelPairs.cpp \
	../audio/ChannelLayout.cpp \
	guis/DelayFilterGUI.cpp \
	guis/DelayFilterGUIFactory.cpp \
	guis/DitherFilterGUI.cpp \
	guis/DitherFilterGUIFactory.cpp \
	../filters/DelayCommand.cpp \
	../filters/DelayFilter.cpp \
	../filters/DelayFilterFactory.cpp \
	guis/IncludeFilterGUI.cpp \
	guis/IncludeFilterGUIFactory.cpp \
	helpers/GUIHelper.cpp \
	../platform/qt/TintedIcon.cpp \
	helpers/FileDialogShellMenu.cpp \
	helpers/PanelFeedEngine.cpp \
	helpers/PanelPreviewFeeder.cpp \
	helpers/PluginUiThreadBridge.cpp \
	helpers/PluginLoadQueue.cpp \
	helpers/BackgroundProbe.cpp \
	helpers/PointSizeDpi.cpp \
	helpers/SpinBoxEditFieldFix.cpp \
	../services/app/QtAppBootstrap.cpp \
	helpers/VstChunkScan.cpp \
	helpers/VstChunkState.cpp \
	helpers/VstPanelCrashMarker.cpp \
	widgets/ResizingLineEdit.cpp \
	widgets/ChannelGraphScene.cpp \
	widgets/ChannelGraphItem.cpp \
	guis/ChannelFilterGUIScene.cpp \
	guis/ChannelFilterGUIChannelItem.cpp \
	guis/GraphicEQFilterGUIFactory.cpp \
	guis/GraphicEQFilterGUI.cpp \
	../filters/GraphicEQCommand.cpp \
	../filters/GraphicEQFilter.cpp \
	../filters/GraphicEQFilterFactory.cpp \
	../libHybridConv-0.1.1/libHybridConv_eapo.cpp \
	../dsp/FftwPlanningPolicy.cpp \
	../dsp/DelayLine.cpp \
	../dsp/FractionalDelay.cpp \
	../dsp/KaiserWindow.cpp \
	../dsp/SilentChannels.cpp \
	../dsp/IrRateConversion.cpp \
	../filters/graphicEq/GainCurveIterator.cpp \
	guis/GraphicEQFilterGUIScene.cpp \
	widgets/FrequencyPlotView.cpp \
	widgets/FrequencyPlotHRuler.cpp \
	widgets/FrequencyPlotVRuler.cpp \
	widgets/FrequencyPlotItem.cpp \
	guis/GraphicEQFilterGUIItem.cpp \
	guis/GraphicEQFilterGUIView.cpp \
	widgets/FrequencyPlotScene.cpp \
	widgets/CompactToolBar.cpp \
	guis/ConvolutionFilterGUIFactory.cpp \
	guis/ConvolutionFilterGUI.cpp \
	guis/MultiConvolutionFilterGUIFactory.cpp \
	guis/MultiConvolutionFilterGUI.cpp \
	guis/SpatialFilterGUIFactory.cpp \
	guis/SubwooferRoutingFilterGUIFactory.cpp \
	helpers/DisableWheelFilter.cpp \
	widgets/EscapableLineEdit.cpp \
	MainWindow.cpp \
	MainWindowParts/MainWindow.Analysis.cpp \
	MainWindowParts/MainWindow.Device.cpp \
	MainWindowParts/MainWindow.Edit.cpp \
	MainWindowParts/MainWindow.FileActions.cpp \
	MainWindowParts/MainWindow.FileIO.cpp \
	MainWindowParts/MainWindow.Frame.cpp \
	MainWindowParts/MainWindow.Phone.cpp \
	phone/BottomSheet.cpp \
	phone/PhoneAppBar.cpp \
	phone/PhoneGraphBar.cpp \
	phone/PhoneLayout.cpp \
	phone/PhoneMessage.cpp \
	phone/PhonePicker.cpp \
	phone/PhoneReflow.cpp \
	phone/PhoneScreenNone.cpp \
	phone/PhoneScroll.cpp \
	phone/PhoneStyle.cpp \
	phone/AppUpdatesNone.cpp \
	phone/ProcessingControl.cpp \
	MainWindowParts/MainWindow.Preferences.cpp \
	MainWindowParts/MainWindow.Probe.cpp \
	MainWindowParts/MainWindow.ViewActions.cpp \
	MainWindowParts/OpenDocument.cpp \
	diagnostics/FrameHitTestProbe.cpp \
	diagnostics/SkinSwitchStorm.cpp \
	ConfigFileCodec.cpp \
	guis/StageFilterGUI.cpp \
	guis/StageFilterGUIFactory.cpp \
	guis/ExpressionFilterGUIFactory.cpp \
	widgets/ResizeCorner.cpp \
	analysis/AnalysisRequestFence.cpp \
	analysis/AnalysisResponse.cpp \
	analysis/ImpulseMeasurement.cpp \
	analysis/ResponseCurveBuilder.cpp \
	../engine/FilterEngine.cpp \
	../engine/FilterEngine.Configuration.cpp \
	../engine/FilterEngine.Process.cpp \
	../engine/FilterEngine.Runtime.cpp \
	../engine/ConfigWatcher.cpp \
	../filters/FilterFactoryRegistry.cpp \
	../engine/FilterConfiguration.cpp \
	../engine/ChannelRoutingPlan.cpp \
	../filters/ChannelCommand.cpp \
	../filters/ChannelFilterFactory.cpp \
	../filters/ExpressionCommand.cpp \
	../filters/ExpressionFilterFactory.cpp \
	../filters/IfCommand.cpp \
	../filters/IfFilterFactory.cpp \
	../filters/StageCommand.cpp \
	../filters/StageFilterFactory.cpp \
	../filters/ConvolutionCommand.cpp \
	../filters/ConvolutionFilterFactory.cpp \
	../filters/IIRCommand.cpp \
	../filters/IIRFilter.cpp \
	../filters/IIRFilterFactory.cpp \
	../filters/IncludeCommand.cpp \
	../filters/IncludeFilterFactory.cpp \
	../filters/LinkwitzTransformCommand.cpp \
	../filters/LinkwitzTransformFilter.cpp \
	../filters/LinkwitzTransformFilterFactory.cpp \
	../filters/liveprog/LiveprogCommand.cpp \
	../filters/liveprog/LiveprogFilter.cpp \
	../filters/liveprog/LiveprogFilterFactory.cpp \
	../filters/liveprog/LiveprogScript.cpp \
# Vendored EEL2 virtual machine (see ThirdPartyNotices.txt).
	../filters/liveprog/eel2/cpthread.c \
	../filters/liveprog/eel2/fft.c \
	../filters/liveprog/eel2/nseel-compiler.c \
	../filters/liveprog/eel2/nseel-ram.c \
	../filters/liveprog/eel2/numericSys/codelet.c \
	../filters/liveprog/eel2/numericSys/cpoly.c \
	../filters/liveprog/eel2/numericSys/FFTConvolver.c \
	../filters/liveprog/eel2/numericSys/FilterDesign/cos_fib_paraunitary.c \
	../filters/liveprog/eel2/numericSys/FilterDesign/eqnerror.c \
	../filters/liveprog/eel2/numericSys/FilterDesign/firls.c \
	../filters/liveprog/eel2/numericSys/FilterDesign/generalFdesign.c \
	../filters/liveprog/eel2/numericSys/FilterDesign/polyphaseASRC.c \
	../filters/liveprog/eel2/numericSys/FilterDesign/polyphaseFilterbank.c \
	../filters/liveprog/eel2/numericSys/HPFloat/atox.c \
	../filters/liveprog/eel2/numericSys/HPFloat/constant.c \
	../filters/liveprog/eel2/numericSys/HPFloat/cxaop.c \
	../filters/liveprog/eel2/numericSys/HPFloat/cxbasic.c \
	../filters/liveprog/eel2/numericSys/HPFloat/cxconstant.c \
	../filters/liveprog/eel2/numericSys/HPFloat/cxconvf.c \
	../filters/liveprog/eel2/numericSys/HPFloat/cxexp.c \
	../filters/liveprog/eel2/numericSys/HPFloat/cxhypb.c \
	../filters/liveprog/eel2/numericSys/HPFloat/cxidiv.c \
	../filters/liveprog/eel2/numericSys/HPFloat/cxpow.c \
	../filters/liveprog/eel2/numericSys/HPFloat/cxprcmp.c \
	../filters/liveprog/eel2/numericSys/HPFloat/cxtrig.c \
	../filters/liveprog/eel2/numericSys/HPFloat/hpaconf.c \
	../filters/liveprog/eel2/numericSys/HPFloat/prcxpr.c \
	../filters/liveprog/eel2/numericSys/HPFloat/print.c \
	../filters/liveprog/eel2/numericSys/HPFloat/prxpr.c \
	../filters/liveprog/eel2/numericSys/HPFloat/sfmod.c \
	../filters/liveprog/eel2/numericSys/HPFloat/shift.c \
	../filters/liveprog/eel2/numericSys/HPFloat/xadd.c \
	../filters/liveprog/eel2/numericSys/HPFloat/xchcof.c \
	../filters/liveprog/eel2/numericSys/HPFloat/xdiv.c \
	../filters/liveprog/eel2/numericSys/HPFloat/xevtch.c \
	../filters/liveprog/eel2/numericSys/HPFloat/xexp.c \
	../filters/liveprog/eel2/numericSys/HPFloat/xfmod.c \
	../filters/liveprog/eel2/numericSys/HPFloat/xfrac.c \
	../filters/liveprog/eel2/numericSys/HPFloat/xhypb.c \
	../filters/liveprog/eel2/numericSys/HPFloat/xivhypb.c \
	../filters/liveprog/eel2/numericSys/HPFloat/xivtrg.c \
	../filters/liveprog/eel2/numericSys/HPFloat/xlog.c \
	../filters/liveprog/eel2/numericSys/HPFloat/xmul.c \
	../filters/liveprog/eel2/numericSys/HPFloat/xneg.c \
	../filters/liveprog/eel2/numericSys/HPFloat/xprcmp.c \
	../filters/liveprog/eel2/numericSys/HPFloat/xpwr.c \
	../filters/liveprog/eel2/numericSys/HPFloat/xsigerr.c \
	../filters/liveprog/eel2/numericSys/HPFloat/xsqrt.c \
	../filters/liveprog/eel2/numericSys/HPFloat/xtodbl.c \
	../filters/liveprog/eel2/numericSys/HPFloat/xtoflt.c \
	../filters/liveprog/eel2/numericSys/HPFloat/xtrig.c \
	../filters/liveprog/eel2/numericSys/libsamplerate/samplerate.c \
	../filters/liveprog/eel2/numericSys/libsamplerate/src_linear.c \
	../filters/liveprog/eel2/numericSys/libsamplerate/src_sinc.c \
	../filters/liveprog/eel2/numericSys/MersenneTwister.c \
	../filters/liveprog/eel2/numericSys/quadprog.c \
	../filters/liveprog/eel2/numericSys/SolveLinearSystem/inv.c \
	../filters/liveprog/eel2/numericSys/SolveLinearSystem/mldivide.c \
	../filters/liveprog/eel2/numericSys/SolveLinearSystem/mrdivide.c \
	../filters/liveprog/eel2/numericSys/SolveLinearSystem/pinv.c \
	../filters/liveprog/eel2/numericSys/SolveLinearSystem/qr_fact.c \
	../filters/liveprog/eel2/numericSys/solvopt.c \
	../filters/liveprog/eel2/s_str.c \
	../filters/liveprog/eel2/y.tab.c \
	../filters/ChannelFilter.cpp \
	../filters/ConvolutionFilter.cpp \
	../filters/ImpulseResponseConvolver.cpp \
	../services/security/ConfigFileReference.cpp \
	../services/security/ConfigPathPolicy.cpp \
	../filters/MultiConvolutionCommand.cpp \
	../filters/MultiConvolutionFilter.cpp \
	../filters/MultiConvolutionFilterFactory.cpp \
	../filters/NewChannelCommand.cpp \
	../filters/NewChannelFilter.cpp \
	../filters/NewChannelFilterFactory.cpp \
	../filters/subwooferRouting/SubwooferRoutingCommand.cpp \
	../filters/subwooferRouting/SubwooferRoutingFilter.cpp \
	../filters/subwooferRouting/SubwooferRoutingFilterFactory.cpp \
	../SubwooferRoutingCore/src/Compiler.cpp \
	../SubwooferRoutingCore/src/Crossover.cpp \
	../SubwooferRoutingCore/src/Graph.cpp \
	../SubwooferRoutingCore/src/Json.cpp \
	../SubwooferRoutingCore/src/Preset.cpp \
	../SubwooferRoutingCore/src/Processor.cpp \
	../SubwooferRoutingCore/src/StateCodec.cpp \
	../SubwooferRoutingCore/src/Text.cpp \
	../filters/HilbertCommand.cpp \
	../filters/HilbertFilter.cpp \
	../filters/HilbertFilterFactory.cpp \
	../filters/EffectCommands.cpp \
	../filters/EffectFilterFactory.cpp \
	../filters/ToneEffectFilter.cpp \
	../filters/HarmonicsFilter.cpp \
	../filters/StereoWidthFilter.cpp \
	../filters/effects/EffectDesign.cpp \
	../filters/effects/ParallelTone.cpp \
	../filters/effects/BassCompressor.cpp \
	../filters/CompressedBassFilter.cpp \
	../filters/effects/HarmonicsProcessor.cpp \
	../filters/effects/HalfBand.cpp \
	../filters/VelvetCommand.cpp \
	../filters/VelvetFilter.cpp \
	../filters/VelvetFilterFactory.cpp \
	../filters/velvet/VelvetProcessor.cpp \
	../engine/ConfigurationFileReader.cpp \
	../engine/ConfigurationFileReaderCommon.cpp \
	../filters/IrCache.cpp \
	../parser/ParserExtensions.cpp \
	../parser/EngineParser.cpp \
	../parser/RegexFunctions.cpp \
	../parser/RegistryFunctions.cpp \
	../parser/StringOperators.cpp \
	AnalysisThread.cpp \
	widgets/ExponentialSpinBox.cpp \
	FilterTableMimeData.cpp \
	CustomStyle.cpp \
	../devices/AbstractAPOInfo.cpp \
	../devices/AsioAPOInfo.cpp \
	../asio/AsioRegistration.cpp \
	../asio/RateConverter.cpp \
	../services/registry/ClsidRegistration.cpp \
	../asio/WrapperRecord.cpp \
	../asio/StreamFacts.cpp \
	../devices/VoicemeeterAPOInfo.cpp \
	../vst/AbstractLibrary.cpp \
	../vst/VST3PluginIIDs.cpp \
	../vst/ChunkBase64.cpp \
	../vst/VSTPluginLibrary.cpp \
	../vst/VST3Lifecycle.cpp \
	../vst/VST3SpeakerMapping.cpp \
	guis/VSTPluginFilterGUI.cpp \
	guis/VSTPluginFilterGUIFactory.cpp \
	guis/VSTPluginFilterGUIDialog.cpp \
	../filters/VSTPluginCommand.cpp \
	../filters/VSTChannelPlan.cpp \
	../filters/VSTPluginFilter.cpp \
	../filters/VSTPluginFilterFactory.cpp \
	../vst/PluginUiThread.cpp \
	../vst/FaultQuarantine.cpp \
	../vst/InstanceBringUp.cpp \
	../vst/PanelOpening.cpp \
	../vst/VSTPluginInstance.cpp \
	../vst/VST2Instance.cpp \
	../vst/VST3Instance.cpp \
	../vst/VST3Instance.Editor.cpp \
	../vst/VST3Instance.Processing.cpp \
	../vst/VST3Instance.State.cpp \
	../diagnostics/performance/PerfProfile.cpp \
	guis/LoudnessCorrectionFilterGUI.cpp \
	guis/LoudnessCorrectionFilterGUIFactory.cpp \
	../filters/loudnessCorrection/LoudnessCorrectionCommand.cpp \
	../filters/loudnessCorrection/LoudnessCorrectionFilter.cpp \
	../filters/loudnessCorrection/LoudnessCorrectionFilterFactory.cpp \
	../filters/loudnessCorrection/VolumeController.cpp \
	guis/LoudnessCorrectionFilterGUIDialog.cpp \
	guis/LinkwitzTransformFilterGUI.cpp \
	guis/LinkwitzTransformFilterGUIFactory.cpp \
	guis/LiveprogFilterGUI.cpp \
	guis/LiveprogFilterGUIDialog.cpp \
	guis/LiveprogFilterGUIFactory.cpp \
	helpers/CrashHandler.cpp \
	helpers/QtSndfileHandle.cpp \
	gallery/GalleryAnalysisPointer.cpp \
	gallery/GalleryGates.cpp \
	gallery/GalleryKnobSpecimen.cpp \
	gallery/GalleryOutlineCheck.cpp \
	gallery/GalleryProbes.cpp \
	gallery/GallerySelfTests.cpp \
	gallery/GallerySkinShots.cpp \
	gallery/GalleryStallWatch.cpp \
	gallery/GallerySupport.cpp \
	gallery/GalleryTabCheck.cpp \
	gallery/GateHarness.cpp \
	SkinManager.cpp \
	skins/ISkin.cpp \
	skins/Skins.cpp \
	skins/HeritageSkin.cpp \
	skins/shared/SkinFileIcons.cpp \
	skins/SkinThemeData.cpp \
	widgets/AddCardRow.cpp \
	widgets/ActivatableListChrome.cpp \
	widgets/AudioKnob.cpp \
	widgets/FilterInsertSeam.cpp \
	widgets/GraphicEQPlotWidget.cpp \
	widgets/SpatialFieldRefresh.cpp \
	widgets/SpatialFieldView.cpp \
	widgets/FlowLayout.cpp \
	widgets/CommandRowFrame.cpp \
	widgets/SkinComboBox.cpp \
	widgets/cards/ChannelCardEditor.cpp \
	widgets/cards/ChannelSelectionModel.cpp \
	widgets/cards/ConvolutionFileInfo.cpp \
	widgets/cards/ConvolutionCardEditor.cpp \
	widgets/cards/SubwooferRoutingCardEditor.cpp \
	widgets/subwooferrouting/SubwooferRoutingDefaults.cpp \
	widgets/subwooferrouting/SubwooferRoutingEditorDialog.cpp \
	widgets/subwooferrouting/SubwooferRoutingResponseView.cpp \
	widgets/subwooferrouting/SubwooferRoutingStateReads.cpp \
	widgets/subwooferrouting/SubwooferRoutingUiState.cpp \
	widgets/subwooferrouting/SubwooferRoutingUiModel.cpp \
	widgets/routing/SubwooferRoutingRoutingAdapter.cpp \
	widgets/cards/SubwooferRoutingCardState.cpp \
	widgets/cards/MultiConvolutionCardEditor.cpp \
	widgets/cards/CommentCardEditor.cpp \
	widgets/cards/DeviceCardEditor.cpp \
	widgets/cards/NewChannelCardEditor.cpp \
	widgets/cards/NewChannelListModel.cpp \
	widgets/cards/SendCardEditor.cpp \
	widgets/cards/SendCardModel.cpp \
	widgets/cards/ChipRow.cpp \
	widgets/cards/StageCardEditor.cpp \
	widgets/cards/StageSelectionModel.cpp \
	widgets/cards/DitherCardEditor.cpp \
	widgets/cards/DitherCardModel.cpp \
	widgets/cards/SpatialObjectsCardEditor.cpp \
	widgets/cards/SpatialObjectsCardModel.cpp \
	widgets/cards/DeviceSelectionModel.cpp \
	widgets/cards/FilterCardEditorFactory.cpp \
	widgets/cards/DelayCardEditor.cpp \
	widgets/cards/FilterCardEditorRegistry.cpp \
	widgets/cards/FileReferenceController.Dialogs.cpp \
	widgets/cards/FileReferenceController.Probe.cpp \
	widgets/cards/FileReferenceController.cpp \
	widgets/cards/IrRateVerdict.cpp \
	widgets/cards/ReferenceProbeRequests.cpp \
	widgets/cards/ReferencePresence.cpp \
	widgets/cards/GraphicEQCsv.cpp \
	widgets/cards/GraphicEQCardEditor.cpp \
	widgets/cards/IIRCardEditor.cpp \
	widgets/cards/AllPassCardEditor.cpp \
	widgets/cards/LogKnobScale.cpp \
	widgets/cards/EffectCardEditor.cpp \
	widgets/cards/EffectCardModel.cpp \
	widgets/cards/HilbertCardEditor.cpp \
	widgets/cards/VelvetCardEditor.cpp \
	widgets/cards/FilterCardEditorRouter.cpp \
	widgets/cards/FilterLineCard.cpp \
	analysis/AnalysisViewController.cpp \
	analysis/AnalysisPanelState.cpp \
	widgets/cards/IncludeCardEditor.cpp \
	widgets/cards/PreampCardEditor.cpp \
	widgets/cards/ScalarKnobCardEditor.cpp \
	widgets/cards/ReferenceCardView.cpp \
	widgets/cards/ReferenceCardState.cpp \
	widgets/cards/DefaultReferenceCardView.cpp \
	widgets/cards/VSTBusModel.cpp \
	widgets/cards/VSTBusVerdict.cpp \
	widgets/cards/VSTBusStrip.cpp \
	widgets/cards/VSTSlotFillModel.cpp \
	widgets/cards/VSTSlotFillBlock.cpp \
	widgets/cards/VSTSlotFillRail.cpp \
	widgets/cards/VSTRowDocument.cpp \
	widgets/cards/VSTPluginSession.cpp \
	widgets/cards/VSTPanelIntent.cpp \
	widgets/cards/VSTCardEditor.cpp \
	widgets/ElidedLabel.cpp \
	widgets/EditableValue.cpp \
	widgets/EditableValueText.cpp \
	widgets/ChBadge.cpp \
	widgets/EqGraphView.cpp \
	widgets/SegmentedControl.cpp \
	widgets/FilterCardModel.cpp \
	widgets/FilterRowGuiPolicy.cpp \
	widgets/CommandRowFacts.cpp \
	widgets/FilterCommandCatalog.cpp \
	widgets/FilterCardRow.cpp \
	widgets/ChannelFlow.cpp \
	widgets/FilterListModel.cpp \
	widgets/FilterListUndo.cpp \
	widgets/FilterPickerModel.cpp \
	widgets/FilterPickerView.cpp \
	widgets/UpdateToast.cpp \
	widgets/MainToolbarKit.cpp \
	widgets/DeviceFormatBadgeState.cpp \
	widgets/ValueScrubBox.cpp \
	widgets/DialogChrome.cpp \
	widgets/TitleBar.cpp \
	widgets/TitleBarSkin.cpp \
	widgets/WindowOutline.cpp \
	widgets/routing/CopyRoutingAdapter.cpp \
	widgets/routing/RoutingFold.cpp \
	widgets/routing/MultiConvolutionRoutingAdapter.cpp \
	widgets/routing/RoutingGridModel.cpp \
	widgets/routing/RoutingSectionHead.cpp \
	widgets/routing/GridRoutingViewBase.cpp \
	widgets/routing/RoutingViewScroll.cpp \
	widgets/routing/SumRoutingViewBase.cpp \
	widgets/DocumentTabWidget.cpp \
	import/ConfigDependencyScanner.cpp \
	import/ImportDialog.cpp \
	import/ImportExecutor.cpp \
	import/CallerProfileCheck.cpp \
	import/LegacyMigration.cpp \
	import/LegacyMigrationPolicy.cpp \
	widgets/DocumentTabBar.cpp

HEADERS  += \
	../platform/windows/FileSharingRetry.h \
	../platform/windows/GuardedRead.h \
	../platform/windows/PointerSlotPatch.h \
	../services/logging/Logging.h \
	../services/logging/TaggedLogger.h \
	../text/WideString.h \
	../text/TextFile.h \
	../platform/windows/TextEncoding.h \
	../services/install/ComSelfRegistration.h \
	../platform/windows/ProcessCommandLine.h \
	../platform/windows/ShellLink.h \
	../platform/windows/ShellContextMenu.h \
	../platform/windows/Win32Error.h \
	../parser/NumericText.h \
	../services/registry/WindowsRegistry.h \
	../services/registry/IRegistry.h \
	../services/registry/RegistryTransaction.h \
	../services/registry/RegistryError.h \
	../services/registry/RegistryPaths.h \
	../services/registry/RegistrySettings.h \
	../platform/windows/WindowsVersion.h \
	../platform/windows/CommandLineQuoting.h \
	../platform/windows/GuidText.h \
	../platform/windows/EndpointId.h \
	../runtime/ipc/DeviceTestPipe.h \
	../services/windows/AudioServiceNames.h \
	../devices/DeviceChange.h \
	../devices/DeviceEnumeration.h \
	../devices/DeviceUninstallSweep.h \
	../services/security/AudioEngineAccess.h \
	../services/diagnostics/InstallDiagnostics.h \
	../services/windows/AudioEngineRestart.h \
	../services/windows/EngineOptionChange.h \
	../services/windows/WindowsService.h \
	../services/install/ApoRegistration.h \
	../services/install/VcRuntime.h \
	../services/shell/StartMenuShortcuts.h \
	../services/audio/AudioFormatProbe.h \
	../services/update/UpdateSession.h \
	../services/update/VelopackBootstrap.h \
	../services/update/UpdateLeftovers.h \
	../parser/LogicalOperators.h \
	IFilterGUIFactory.h \
	FilterGUIFactoryRegistry.h \
	../services/settings/EditorSettings.h \
	helpers/GUIHelper.h \
	helpers/FileDialogShellMenu.h \
	helpers/PanelFeedEngine.h \
	helpers/PanelMonitorGate.h \
	helpers/PanelPreviewFeeder.h \
	helpers/PluginUiThreadBridge.h \
	helpers/PluginLoadQueue.h \
	helpers/BackgroundProbe.h \
	helpers/TroubleshootingNotices.h \
	helpers/WindowFrameHitTest.h \
	helpers/PointSizeDpi.h \
	helpers/SpinBoxEditFieldFix.h \
	../services/app/QtAppBootstrap.h \
	../platform/qt/MotionPreference.h \
	../platform/qt/TintedIcon.h \
	helpers/VstChunkScan.h \
	helpers/VstChunkState.h \
	helpers/VstPanelCall.h \
	helpers/VstPanelCrashMarker.h \
	stable.h \
	IFilterGUI.h \
	guis/PreampFilterGUI.h \
	guis/PreampFilterGUIFactory.h \
	guis/CommentFilterGUIFactory.h \
	guis/CommentFilterGUI.h \
	FilterTable.h \
	../filters/PreampCommand.h \
	../filters/PreampFilter.h \
	../filters/PreampFilterFactory.h \
	../runtime/ipc/SendRing.h \
	../runtime/ipc/SendResampler.h \
	../runtime/ipc/EngineBeacon.h \
	../runtime/ipc/TailBeacon.h \
	../runtime/ipc/SpatialBeacon.h \
	../runtime/ipc/SendRingWin32.h \
	../spatial/SpeakerLayout.h \
	../spatial/VbapTable.h \
	../spatial/LowFrequencyNormalizer.h \
	../spatial/ObjectPacket.h \
	../spatial/ObjectFeed.h \
	../spatial/ObjectMetadata.h \
	../spatial/ObjectMixer.h \
	../spatial/ObjectCapture.h \
	../spatial/ObjectCaptureLayout.h \
	../runtime/memory/AlignedMemory.h \
	FilterTableRow.h \
	FilterTemplate.h \
	guis/DeviceFilterGUI.h \
	guis/DeviceFilterGUIFactory.h \
	../devices/ApoRuntimeFacts.h \
	../devices/HostAutoStart.h \
	../devices/ResidentHostLauncher.h \
	../devices/ReceiverEndpoints.h \
	../asio/HostLaunch.h \
	../devices/DeviceAPOInfo.h \
	../devices/DevicePlan.h \
	../devices/DeviceTestPlan.h \
	../devices/DeviceTestRun.h \
	../devices/DeviceTestReceiver.h \
	../devices/DeviceTestWire.h \
	../devices/ReportedOperation.h \
	../devices/DeviceException.h \
	../runtime/errors/WideError.h \
	guis/DeviceFilterGUIDialog.h \
	../filters/DeviceCommand.h \
	../filters/DeviceFilterFactory.h \
	guis/ChannelFilterGUIDialog.h \
	guis/ChannelFilterGUI.h \
	guis/ChannelFilterGUIFactory.h \
	guis/BiQuadFilterGUI.h \
	guis/BiQuadWidthConversion.h \
	../filters/BiQuad.h \
	../filters/BiQuadCommand.h \
	../filters/BiQuadFilter.h \
	../filters/BiQuadFilterFactory.h \
	guis/BiQuadFilterGUIFactory.h \
	guis/CopyFilterGUIFactory.h \
	guis/CopyFilterGUI.h \
	guis/CopyFilterGUIConnectionItem.h \
	guis/CopyFilterGUIChannelItem.h \
	../filters/CopyCommand.h \
	../filters/CopyFilter.h \
	../filters/SendCommand.h \
	../filters/SendFilter.h \
	../filters/SendFilterFactory.h \
	../filters/SpatialObjectsCommand.h \
	../filters/SpatialObjectsFilter.h \
	../filters/SpatialObjectsFilterFactory.h \
	../filters/SendLink.h \
	../filters/DitherCommand.h \
	../filters/DitherFilter.h \
	../filters/DynamicsFilter.h \
	../filters/DynamicsCommand.h \
	../filters/DitherFilterFactory.h \
	../filters/dither/AirwindowsDither.h \
	../filters/dither/DitherKernels.h \
	../filters/CopyFilterFactory.h \
	../engine/IFilter.h \
	../engine/IFilterFactory.h \
	../engine/LatencyMath.h \
	guis/CopyFilterGUIScene.h \
	guis/CopyFilterGUIForm.h \
	guis/CopyFilterGUIRow.h \
	helpers/GUIChannelHelper.h \
	../audio/ChannelPairs.h \
	../audio/ChannelLayout.h \
	../audio/SampleFormat.h \
	../audio/SilenceLevel.h \
	guis/DelayFilterGUI.h \
	guis/DelayFilterGUIFactory.h \
	guis/DitherFilterGUI.h \
	guis/DitherFilterGUIFactory.h \
	../filters/DelayCommand.h \
	../filters/DelayFilter.h \
	../filters/DelayFilterFactory.h \
	guis/IncludeFilterGUI.h \
	guis/IncludeFilterGUIFactory.h \
	widgets/ResizingLineEdit.h \
	widgets/ChannelGraphScene.h \
	widgets/ChannelGraphItem.h \
	guis/ChannelFilterGUIScene.h \
	guis/ChannelFilterGUIChannelItem.h \
	guis/GraphicEQFilterGUIFactory.h \
	guis/GraphicEQFilterGUI.h \
	../filters/GraphicEQCommand.h \
	../filters/GraphicEQFilter.h \
	../filters/GraphicEQFilterFactory.h \
	../libHybridConv-0.1.1/libHybridConv_eapo.h \
	../dsp/FftwPlanningPolicy.h \
	../dsp/DelayLine.h \
	../dsp/FractionalDelay.h \
	../dsp/KaiserWindow.h \
	../dsp/SilentChannels.h \
	../dsp/IrRateConversion.h \
	../dsp/SampleConversion.h \
	../runtime/WeakValueCache.h \
	../filters/graphicEq/GainCurveIterator.h \
	guis/GraphicEQFilterGUIScene.h \
	widgets/FrequencyPlotView.h \
	widgets/FrequencyPlotHRuler.h \
	widgets/FrequencyPlotVRuler.h \
	widgets/FrequencyPlotItem.h \
	guis/GraphicEQFilterGUIItem.h \
	guis/GraphicEQFilterGUIView.h \
	widgets/FrequencyPlotScene.h \
	widgets/CompactToolBar.h \
	guis/ConvolutionFilterGUIFactory.h \
	guis/ConvolutionFilterGUI.h \
	guis/MultiConvolutionFilterGUIFactory.h \
	guis/MultiConvolutionFilterGUI.h \
	guis/SpatialFilterGUIFactory.h \
	guis/SubwooferRoutingFilterGUIFactory.h \
	helpers/AnalysisWorkerRecovery.h \
	helpers/DisableWheelFilter.h \
	widgets/EscapableLineEdit.h \
	../version.h \
	../stdafx.h \
	MainWindow.h \
	MainWindowProbe.h \
	phone/BottomSheet.h \
	phone/PhoneAppBar.h \
	phone/PhoneGraphBar.h \
	phone/PhoneLayout.h \
	phone/PhoneMessage.h \
	phone/PhonePicker.h \
	phone/PhoneReflow.h \
	phone/PhoneScreen.h \
	phone/PhoneScroll.h \
	phone/PhoneStyle.h \
	phone/AppUpdates.h \
	phone/ProcessingControl.h \
	MainWindowParts/OpenDocument.h \
	ConfigFileCodec.h \
	guis/StageFilterGUI.h \
	guis/StageFilterGUIFactory.h \
	guis/ExpressionFilterGUIFactory.h \
	widgets/ResizeCorner.h \
	analysis/AnalysisMetric.h \
	analysis/AnalysisRequestFence.h \
	analysis/AnalysisResponse.h \
	analysis/ImpulseMeasurement.h \
	analysis/ResponseCurveBuilder.h \
	../engine/FilterEngine.h \
	../engine/FilterSetupFailure.h \
	../engine/IInputTap.h \
	../engine/ConfigWatcher.h \
	../engine/FilterConfiguration.h \
	../engine/ChannelRoutingPlan.h \
	../filters/ChannelFilterFactory.h \
	../filters/ExpressionCommand.h \
	../filters/ExpressionFilterFactory.h \
	../filters/IfCommand.h \
	../filters/IfFilterFactory.h \
	../filters/StageCommand.h \
	../filters/StageFilterFactory.h \
	../services/security/ConfigFileReference.h \
	../services/security/ConfigPathPolicy.h \
	../filters/ConvolutionFilterFactory.h \
	../filters/IIRCommand.h \
	../filters/IIRFilter.h \
	../filters/IIRFilterFactory.h \
	../filters/IncludeCommand.h \
	../filters/IncludeFilterFactory.h \
	../filters/ChannelCommand.h \
	../filters/NewChannelCommand.h \
	../filters/NewChannelFilter.h \
	../filters/NewChannelFilterFactory.h \
	../filters/ChannelFilter.h \
	../filters/ConvolutionCommand.h \
	../filters/ConvolutionFilter.h \
	../filters/ImpulseResponseConvolver.h \
	../filters/IrCache.h \
	../filters/ConvolverArray.h \
	../filters/ConvolverBank.h \
	../filters/ConvolverProcess.h \
	../runtime/concurrency/FanOutGovernor.h \
	../runtime/concurrency/RealtimeFanOut.h \
	../platform/windows/CpuTopology.h \
	../runtime/concurrency/CorePlacement.h \
	../services/power/ProcessorFloorGovernor.h \
	../services/power/ProcessorPowerPolicy.h \
	../services/power/ProcessorFloor.h \
	../filters/subwooferRouting/SubwooferRoutingCommand.h \
	../filters/subwooferRouting/SubwooferRoutingFilter.h \
	../filters/subwooferRouting/SubwooferRoutingFilterFactory.h \
	../filters/HilbertCommand.h \
	../filters/HilbertFilter.h \
	../filters/HilbertFilterFactory.h \
	../filters/EffectCommands.h \
	../filters/EffectFilterFactory.h \
	../filters/ToneEffectFilter.h \
	../filters/HarmonicsFilter.h \
	../filters/StereoWidthFilter.h \
	../filters/effects/EffectDesign.h \
	../filters/effects/ParallelTone.h \
	../filters/effects/BassCompressor.h \
	../filters/CompressedBassFilter.h \
	../filters/effects/HarmonicsProcessor.h \
	../filters/effects/HalfBand.h \
	../filters/VelvetCommand.h \
	../filters/VelvetFilter.h \
	../filters/VelvetFilterFactory.h \
	../filters/velvet/VelvetProcessor.h \
	../parser/RegexFunctions.h \
	../parser/RegistryFunctions.h \
	../parser/ParserExtensions.h \
	../parser/EngineParser.h \
	../parser/StringOperators.h \
	AnalysisThread.h \
	widgets/ExponentialSpinBox.h \
	FilterTableMimeData.h \
	CustomStyle.h \
	../devices/AbstractAPOInfo.h \
	../devices/AsioAPOInfo.h \
	../asio/AsioRegistration.h \
	../asio/EntryOptions.h \
	../asio/RateConverter.h \
	../asio/WrapperRecord.h \
	../asio/StreamFacts.h \
	../asio/StreamProcessor.h \
	../devices/VoicemeeterAPOInfo.h \
	../vst/AbstractLibrary.h \
	../vst/VSTPluginLibrary.h \
	../vst/PluginResidency.h \
	guis/VSTPluginFilterGUI.h \
	guis/VSTPluginFilterGUIFactory.h \
	guis/VSTPluginFilterGUIDialog.h \
	../filters/VSTPluginCommand.h \
	../filters/VSTChannelPlan.h \
	../filters/VSTPluginFilter.h \
	../filters/VSTPluginFilterFactory.h \
	../vst/PluginUiThread.h \
	../vst/PluginCallGuard.h \
	../vst/FaultQuarantine.h \
	../vst/InstanceBringUp.h \
	../vst/PanelOpening.h \
	../vst/VSTPluginInstance.h \
	../vst/VST3Instance.h \
	../vst/VST3HostContext.h \
	../vst/VST3MemoryStream.h \
	../vst/ChunkBase64.h \
	../vst/VSTChunkBase64.h \
	../vst/VSTBoundedString.h \
	../vst/VST3Lifecycle.h \
	../vst/VST3SpeakerMapping.h \
	guis/LoudnessCorrectionFilterGUI.h \
	guis/LoudnessCorrectionFilterGUIFactory.h \
	../filters/loudnessCorrection/LoudnessCorrectionCommand.h \
	../filters/loudnessCorrection/LoudnessCorrectionFilter.h \
	../filters/loudnessCorrection/LoudnessCorrectionFilterFactory.h \
	../filters/loudnessCorrection/VolumeController.h \
	guis/LoudnessCorrectionFilterGUIDialog.h \
	guis/LinkwitzTransformFilterGUI.h \
	guis/LinkwitzTransformFilterGUIFactory.h \
	guis/LiveprogFilterGUI.h \
	guis/LiveprogFilterGUIDialog.h \
	guis/LiveprogFilterGUIFactory.h \
	helpers/CrashHandler.h \
	diagnostics/ToolbarPixelProbe.h \
	diagnostics/FrameHitTestProbe.h \
	diagnostics/SkinSwitchStorm.h \
	helpers/QtSndfileHandle.h \
	EditorGates.h \
	EditorGateArguments.h \
	SkinGallery.h \
	gallery/GalleryOutlineCheck.h \
	gallery/GalleryStallWatch.h \
	gallery/GallerySupport.h \
	gallery/GalleryTabCheck.h \
	gallery/GateHarness.h \
	SkinTokens.h \
	SkinManager.h \
	skins/ISkin.h \
	skins/SpatialFieldState.h \
	skins/Skins.h \
	skins/HeritageSkin.h \
	skins/shared/SkinFileIcons.h \
	skins/shared/SkinChromeOverlay.h \
	skins/shared/SkinPaint.h \
	skins/shared/SkinSupport.h \
	skins/SkinThemeData.h \
	widgets/AddCardRow.h \
	widgets/ActivatableListChrome.h \
	widgets/AudioKnob.h \
	widgets/KnobTravel.h \
	widgets/FilterInsertSeam.h \
	widgets/GraphicEQPlotWidget.h \
	widgets/SpatialFieldRefresh.h \
	widgets/SpatialFieldView.h \
	widgets/FlowLayout.h \
	widgets/CommandRowFrame.h \
	widgets/ButtonName.h \
	widgets/StyleRefresh.h \
	widgets/SkinComboBox.h \
	widgets/cards/ChannelCardEditor.h \
	widgets/cards/ChannelSelectionModel.h \
	widgets/cards/ConvolutionReadout.h \
	widgets/cards/ConvolutionFileInfo.h \
	widgets/cards/ConvolutionCardEditor.h \
	widgets/cards/SubwooferRoutingCardEditor.h \
	widgets/subwooferrouting/SubwooferRoutingDefaults.h \
	widgets/subwooferrouting/SubwooferRoutingEditorDialog.h \
	widgets/subwooferrouting/SubwooferRoutingResponseView.h \
	widgets/subwooferrouting/SubwooferRoutingStateReads.h \
	widgets/subwooferrouting/SubwooferRoutingUiState.h \
	widgets/subwooferrouting/SubwooferRoutingUiModel.h \
	widgets/routing/SubwooferRoutingRoutingAdapter.h \
	widgets/cards/SubwooferRoutingCardState.h \
	widgets/cards/MultiConvolutionCardEditor.h \
	widgets/cards/CommentCardEditor.h \
	widgets/cards/DeviceCardEditor.h \
	widgets/cards/NewChannelCardEditor.h \
	widgets/cards/NewChannelListModel.h \
	widgets/cards/SendCardEditor.h \
	widgets/cards/SendCardModel.h \
	widgets/cards/CardValidationMessage.h \
	widgets/cards/ChipRow.h \
	widgets/cards/StageCardEditor.h \
	widgets/cards/StageSelectionModel.h \
	widgets/cards/DitherCardEditor.h \
	widgets/cards/DitherCardModel.h \
	widgets/cards/SpatialObjectsCardEditor.h \
	widgets/cards/SpatialObjectsCardModel.h \
	widgets/cards/DeviceSelectionModel.h \
	widgets/cards/FilterCardEditorFactory.h \
	widgets/cards/DelayCardEditor.h \
	widgets/cards/FilterCardEditorRegistry.h \
	widgets/cards/FilterLineCard.h \
	widgets/cards/FileReferenceController.h \
	widgets/cards/IrRateVerdict.h \
	widgets/cards/ReferenceProbeRequests.h \
	widgets/cards/ReferencePresence.h \
	widgets/cards/GraphicEQCsv.h \
	widgets/cards/GraphicEQCardEditor.h \
	widgets/cards/IIRCardEditor.h \
	widgets/cards/AllPassCardEditor.h \
	widgets/cards/LogKnobScale.h \
	widgets/cards/EffectCardEditor.h \
	widgets/cards/EffectCardModel.h \
	widgets/cards/HilbertCardEditor.h \
	widgets/cards/VelvetCardEditor.h \
	analysis/AnalysisViewController.h \
	analysis/AnalysisPanelState.h \
	widgets/cards/IncludeCardEditor.h \
	widgets/cards/PreampCardEditor.h \
	widgets/cards/ScalarKnobCardEditor.h \
	widgets/cards/ReferenceCardView.h \
	widgets/cards/DefaultReferenceCardView.h \
	widgets/cards/VSTBusModel.h \
	widgets/cards/VSTBusVerdict.h \
	widgets/cards/VSTBusStrip.h \
	widgets/cards/VSTSlotFillModel.h \
	widgets/cards/VSTSlotFillBlock.h \
	widgets/cards/VSTSlotFillRail.h \
	widgets/cards/VSTRowDocument.h \
	widgets/cards/VSTPluginSession.h \
	widgets/cards/VSTAutomatedRead.h \
	widgets/cards/VSTPanelIntent.h \
	widgets/cards/VSTCardEditor.h \
	widgets/ElidedLabel.h \
	widgets/EditableValue.h \
	widgets/EditableValueText.h \
	widgets/ChBadge.h \
	widgets/EqGraphView.h \
	widgets/SegmentedControl.h \
	widgets/FilterCardModel.h \
	widgets/FilterRowGuiPolicy.h \
	widgets/CommandRowFacts.h \
	widgets/CommandRowInfo.h \
	widgets/FilterCardKind.h \
	widgets/FilterCommandCatalog.h \
	widgets/FilterCardRow.h \
	widgets/ChannelFlow.h \
	widgets/FilterListModel.h \
	widgets/FilterListUndo.h \
	widgets/FilterPickerModel.h \
	widgets/FilterPickerView.h \
	widgets/UpdateToast.h \
	widgets/MainToolbarKit.h \
	widgets/DeviceFormatBadgeState.h \
	widgets/ValueScrubBox.h \
	widgets/DialogChrome.h \
	widgets/TitleBar.h \
	widgets/TitleBarSkin.h \
	widgets/WindowOutline.h \
	widgets/routing/ChannelIdentity.h \
	widgets/routing/CopyRoutingAdapter.h \
	widgets/routing/RoutingFold.h \
	widgets/routing/MultiConvolutionRoutingAdapter.h \
	widgets/routing/IRoutingRenderer.h \
	widgets/routing/RoutingGridModel.h \
	widgets/routing/RoutingSectionHead.h \
	widgets/routing/RoutingChannelEditor.h \
	widgets/routing/GridRoutingViewBase.h \
	widgets/routing/RoutingViewScroll.h \
	widgets/routing/SumRoutingViewBase.h \
	widgets/DocumentTabWidget.h \
	import/ConfigDependencyScanner.h \
	import/ImportDialog.h \
	import/ImportExecutor.h \
	import/ImportFileSystem.h \
	import/ImportManifest.h \
	import/CallerProfileCheck.h \
	../services/security/ConfigDirectoryHandles.h \
	import/LegacyMigration.h \
	import/LegacyMigrationPolicy.h \
	widgets/DocumentTabBar.h

FORMS    += \
	guis/PreampFilterGUI.ui \
	guis/CommentFilterGUI.ui \
	FilterTableRow.ui \
	guis/DeviceFilterGUI.ui \
	guis/DeviceFilterGUIDialog.ui \
	guis/ChannelFilterGUIDialog.ui \
	guis/ChannelFilterGUI.ui \
	guis/BiQuadFilterGUI.ui \
	guis/CopyFilterGUI.ui \
	guis/CopyFilterGUIRow.ui \
	guis/DelayFilterGUI.ui \
	guis/IncludeFilterGUI.ui \
	guis/GraphicEQFilterGUI.ui \
	guis/ConvolutionFilterGUI.ui \
	MainWindow.ui \
	guis/StageFilterGUI.ui \
	guis/VSTPluginFilterGUI.ui \
	guis/VSTPluginFilterGUIDialog.ui \
	guis/LoudnessCorrectionFilterGUI.ui \
	guis/LoudnessCorrectionFilterGUIDialog.ui

# Dependency paths with environment variable support and fallbacks
LIBSNDFILE_INCLUDE = $$(LIBSNDFILE_INCLUDE)
isEmpty(LIBSNDFILE_INCLUDE) {
	LIBSNDFILE_INCLUDE = $$PWD/../deps/libsndfile/include
}
LIBSNDFILE_LIB = $$(LIBSNDFILE_LIB)
isEmpty(LIBSNDFILE_LIB) {
	LIBSNDFILE_LIB = $$PWD/../deps/libsndfile/build/Release
}

FFTW_INCLUDE = $$(FFTW_INCLUDE)
isEmpty(FFTW_INCLUDE) {
	FFTW_INCLUDE = $$PWD/../deps/fftw/include
}

FFTW_LIB = $$(FFTW_LIB)
isEmpty(FFTW_LIB) {
	FFTW_LIB = $$PWD/../deps/fftw/Release
}

MUPARSERX_INCLUDE = $$(MUPARSERX_INCLUDE)
isEmpty(MUPARSERX_INCLUDE) {
	MUPARSERX_INCLUDE = $$PWD/../deps/muparserx/parser
}

MUPARSERX_LIB = $$(MUPARSERX_LIB)
isEmpty(MUPARSERX_LIB) {
	MUPARSERX_LIB = $$PWD/../deps/muparserx/build/Release
}

VELOPACK_INCLUDE = $$(VELOPACK_INCLUDE)
isEmpty(VELOPACK_INCLUDE) {
	VELOPACK_INCLUDE = $$PWD/../deps/velopack_libc/include
}

VST3_SDK = $$(VST3_SDK)
isEmpty(VST3_SDK) {
	VST3_SDK = $$PWD/../deps/vst3sdk
}

# The Editor compiles the Common DSP sources directly (PreampFilter, BiQuadFilter,
# libHybridConv, FilterEngine.Process), which now include hwy/highway.h. Mirror
# Common.vcxproj's HIGHWAY_INCLUDE so qmake finds the Highway headers.
HIGHWAY_INCLUDE = $$(HIGHWAY_INCLUDE)
isEmpty(HIGHWAY_INCLUDE) {
	HIGHWAY_INCLUDE = $$PWD/../deps/highway
}

VELOPACK_LIB = $$(VELOPACK_LIB)
isEmpty(VELOPACK_LIB) {
	VELOPACK_LIB = $$PWD/../deps/velopack_libc/lib
}

# velopack_libc ships per-arch import libs in one folder; pick the matching one.
contains(QT_ARCH, arm64) {
	VELOPACK_IMPORT_LIB = velopack_libc_win_arm64_msvc.dll.lib
} else {
	VELOPACK_IMPORT_LIB = velopack_libc_win_x64_msvc.dll.lib
}

# The Editor's auto-update needs to know which release channel it was built for so
# UpdateManager fetches the matching feed.
!isEmpty(EAPO_UPDATE_CHANNEL) {
	DEFINES += EAPO_UPDATE_CHANNEL=\\\"$$EAPO_UPDATE_CHANNEL\\\"
}

INCLUDEPATH += $$PWD/.. $$PWD/../SubwooferRoutingCore/include $$LIBSNDFILE_INCLUDE $$FFTW_INCLUDE $$MUPARSERX_INCLUDE $$VELOPACK_INCLUDE $$VST3_SDK $$HIGHWAY_INCLUDE
win32 {
LIBS += avrt.lib user32.lib shell32.lib comctl32.lib dwmapi.lib uuid.lib advapi32.lib version.lib ole32.lib Shlwapi.lib authz.lib crypt32.lib dbghelp.lib winmm.lib uiautomationcore.lib sndfile.lib libfftw3.lib $$VELOPACK_IMPORT_LIB

build_pass:CONFIG(debug, debug|release) {
	LIBS += muparserxd.lib
} else {
	LIBS += muparserx.lib
}
}

include($$PWD/../common.pri)
include(skins/studio/studio.pri)
include(skins/minimal/minimal.pri)
include(skins/flat/flat.pri)
include(skins/rack/rack.pri)
include(skins/matrix/matrix.pri)
# The vendored EEL2 C sources (see Common.vcxproj) are third-party code
# compiled as-is, so they do not get the project's /WX: the C-only warning
# level goes to zero after the common.pri include (these are the only .c
# files in the app; the C++ flags carry their own copy of the warning level,
# so this cannot silence the project's own /WX-judged code). The defines
# mirror Common.vcxproj's vendored entries: the VM's stdout hook and the CRT
# deprecation suppressions the upstream code relies on.
win32: QMAKE_CFLAGS_WARN_ON = -W0
win32: QMAKE_CFLAGS += /DCUSTOM_CMD /D_CRT_SECURE_NO_WARNINGS /D_CRT_NONSTDC_NO_WARNINGS
win32: QMAKE_LIBDIR += $$LIBSNDFILE_LIB $$FFTW_LIB $$MUPARSERX_LIB $$VELOPACK_LIB
HEADERS += widgets/cards/VstCardBackend.h
win32: SOURCES += widgets/cards/VstCardBackendWin.cpp
# One Editor per session; the POSIX Editor has its own main and no such rule.
win32: HEADERS += helpers/SingleInstance.h
win32: SOURCES += helpers/SingleInstance.cpp
android: include(android.pri)
linux:!android: include(linuxhost.pri)

# The Editor deliberately does NOT link Common.lib: every engine source it
# needs is compiled directly (SOURCES above) under the Editor's own SIMD
# flags, so the analysis panel's FilterEngine runs with the variant's /arch.
# Linking the MSBuild lib on top used to silently decide symbol ownership by
# link order and let a missing SOURCES entry be papered over by a copy built
# with different flags. A missing engine file now fails the link loudly -
# add it here AND to Common.vcxproj. (audit #146 TD013, maintainer decision
# 2026-07-04)

RESOURCES += \
	Editor.qrc
TRANSLATIONS += translations/Editor_de.ts \
	translations/Editor_fr.ts \
	translations/Editor_ko.ts \
	translations/Editor_zh_CN.ts

win32: RC_FILE = Editor.rc

DISTFILES += ../uncrustify.cfg

HEADERS += \
	../runtime/concurrency/ShutdownSequence.h \
	../services/app/ProcessShutdown.h \
	../platform/windows/ThreadWait.h \
	../devices/AsioEntryWriter.h \
	../devices/EndpointProbe.h \
	../platform/windows/TokenPrivilege.h \
	../platform/windows/WellKnownSids.h \
	../platform/windows/ComError.h \
	../platform/windows/ConsoleOutput.h \
	../platform/windows/ElevatedLaunch.h \
	../services/shell/UnelevatedLaunch.h \
	../platform/windows/TimeStamp.h \
	../services/windows/ServiceWait.h \
	../services/install/InstallWaitBudget.h
