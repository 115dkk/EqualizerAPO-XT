cmake_minimum_required(VERSION 3.22)
set(CMAKE_TRY_COMPILE_TARGET_TYPE STATIC_LIBRARY)
project(EqualizerApoXtAndroidEngine LANGUAGES C CXX)

if(ANDROID)
    set(EAPO_LINUX_HOST OFF)
elseif(CMAKE_SYSTEM_NAME STREQUAL "Linux")
    set(EAPO_LINUX_HOST ON)
else()
    message(FATAL_ERROR "android/engine supports Android or a Linux host")
endif()

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

get_filename_component(EAPO_ROOT "${CMAKE_CURRENT_LIST_DIR}/../.." ABSOLUTE)
if(ANDROID)
    set(EAPO_DEPS "${EAPO_ROOT}/deps/android/${ANDROID_ABI}")
    set(EAPO_ANDROID_SYSROOT_LIB "${CMAKE_SYSROOT}/usr/lib/aarch64-linux-android/${ANDROID_PLATFORM_LEVEL}")
else()
    set(EAPO_DEPS "${EAPO_ROOT}/deps/host/${CMAKE_SYSTEM_PROCESSOR}")
    find_package(Threads REQUIRED)
endif()

set(EAPO_ENGINE_SOURCES
    ${EAPO_ROOT}/asio/RateConverter.cpp
    ${EAPO_ROOT}/asio/RateConverter.h
    ${EAPO_ROOT}/audio/ChannelPairs.cpp
    ${EAPO_ROOT}/audio/ChannelLayout.cpp
    ${EAPO_ROOT}/dsp/DelayLine.cpp
    ${EAPO_ROOT}/dsp/FractionalDelay.cpp
    ${EAPO_ROOT}/dsp/KaiserWindow.cpp
    ${EAPO_ROOT}/dsp/SilentChannels.cpp
    ${EAPO_ROOT}/dsp/IrRateConversion.cpp
    ${EAPO_ROOT}/dsp/IrRateConversion.h
    ${EAPO_ROOT}/dsp/FftwPlanningPolicyPosix.cpp
    ${EAPO_ROOT}/diagnostics/performance/PerfProfile.cpp
    ${EAPO_ROOT}/engine/ChannelRoutingPlan.cpp
    ${EAPO_ROOT}/engine/ConfigWatcherPosix.cpp
    ${EAPO_ROOT}/engine/ConfigurationFileReaderCommon.cpp
    ${EAPO_ROOT}/engine/ConfigurationFileReaderPosix.cpp
    ${EAPO_ROOT}/engine/FilterConfiguration.cpp
    ${EAPO_ROOT}/engine/FilterEngine.cpp
    ${EAPO_ROOT}/engine/FilterEngine.Configuration.cpp
    ${EAPO_ROOT}/engine/FilterEngine.Process.cpp
    ${EAPO_ROOT}/engine/FilterEngine.Runtime.cpp
    ${EAPO_ROOT}/engine/IFilter.cpp
    ${EAPO_ROOT}/filters/FilterFactoryRegistry.cpp
    ${EAPO_ROOT}/filters/BiQuad.cpp
    ${EAPO_ROOT}/filters/BiQuadCommand.cpp
    ${EAPO_ROOT}/filters/BiQuadFilter.cpp
    ${EAPO_ROOT}/filters/BiQuadFilterFactory.cpp
    ${EAPO_ROOT}/filters/ChannelCommand.cpp
    ${EAPO_ROOT}/filters/ChannelFilter.cpp
    ${EAPO_ROOT}/filters/ChannelFilterFactory.cpp
    ${EAPO_ROOT}/filters/NewChannelCommand.cpp
    ${EAPO_ROOT}/filters/NewChannelFilter.cpp
    ${EAPO_ROOT}/filters/NewChannelFilterFactory.cpp
    ${EAPO_ROOT}/filters/ConvolutionCommand.cpp
    ${EAPO_ROOT}/filters/ConvolutionFilter.cpp
    ${EAPO_ROOT}/filters/ImpulseResponseConvolver.cpp
    ${EAPO_ROOT}/services/security/ConfigFileReferencePosix.cpp
    ${EAPO_ROOT}/services/security/ConfigPathPolicyPosix.cpp
    ${EAPO_ROOT}/filters/ConvolutionFilterFactory.cpp
    ${EAPO_ROOT}/filters/IrCache.cpp
    ${EAPO_ROOT}/filters/MultiConvolutionCommand.cpp
    ${EAPO_ROOT}/filters/MultiConvolutionFilter.cpp
    ${EAPO_ROOT}/filters/MultiConvolutionFilterFactory.cpp
    ${EAPO_ROOT}/filters/subwooferRouting/SubwooferRoutingCommand.cpp
    ${EAPO_ROOT}/filters/subwooferRouting/SubwooferRoutingFilter.cpp
    ${EAPO_ROOT}/filters/subwooferRouting/SubwooferRoutingFilterFactory.cpp
    ${EAPO_ROOT}/filters/HilbertCommand.cpp
    ${EAPO_ROOT}/filters/HilbertFilter.cpp
    ${EAPO_ROOT}/filters/HilbertFilterFactory.cpp
    ${EAPO_ROOT}/filters/EffectCommands.cpp
    ${EAPO_ROOT}/filters/EffectFilterFactory.cpp
    ${EAPO_ROOT}/filters/ToneEffectFilter.cpp
    ${EAPO_ROOT}/filters/HarmonicsFilter.cpp
    ${EAPO_ROOT}/filters/StereoWidthFilter.cpp
    ${EAPO_ROOT}/filters/effects/EffectDesign.cpp
    ${EAPO_ROOT}/filters/effects/ParallelTone.cpp
    ${EAPO_ROOT}/filters/effects/BassCompressor.cpp
    ${EAPO_ROOT}/filters/CompressedBassFilter.cpp
    ${EAPO_ROOT}/filters/effects/HarmonicsProcessor.cpp
    ${EAPO_ROOT}/filters/effects/HalfBand.cpp
    ${EAPO_ROOT}/filters/VelvetCommand.cpp
    ${EAPO_ROOT}/filters/VelvetFilter.cpp
    ${EAPO_ROOT}/filters/VelvetFilterFactory.cpp
    ${EAPO_ROOT}/filters/velvet/VelvetProcessor.cpp
    ${EAPO_ROOT}/filters/CopyCommand.cpp
    ${EAPO_ROOT}/filters/CopyFilter.cpp
    ${EAPO_ROOT}/filters/CopyFilterFactory.cpp
    ${EAPO_ROOT}/filters/SendCommand.cpp
    ${EAPO_ROOT}/filters/SendFilter.cpp
    ${EAPO_ROOT}/filters/SendFilterFactory.cpp
    ${EAPO_ROOT}/filters/SendLink.cpp
    ${EAPO_ROOT}/filters/DitherCommand.h
    ${EAPO_ROOT}/filters/DitherCommand.cpp
    ${EAPO_ROOT}/filters/DitherFilter.h
    ${EAPO_ROOT}/filters/DynamicsFilter.h
    ${EAPO_ROOT}/filters/DynamicsCommand.h
    ${EAPO_ROOT}/filters/DitherFilter.cpp
    ${EAPO_ROOT}/filters/DitherFilterFactory.h
    ${EAPO_ROOT}/filters/DitherFilterFactory.cpp
    ${EAPO_ROOT}/filters/dither/AirwindowsDither.h
    ${EAPO_ROOT}/filters/dither/AirwindowsDither.cpp
    ${EAPO_ROOT}/filters/dither/DitherKernels.h
    ${EAPO_ROOT}/filters/dither/DitherKernels.cpp
    ${EAPO_ROOT}/filters/SpatialObjectsCommand.cpp
    ${EAPO_ROOT}/filters/SpatialObjectsFilter.cpp
    ${EAPO_ROOT}/filters/SpatialObjectsFilterFactory.cpp
    ${EAPO_ROOT}/spatial/SpeakerLayout.cpp
    ${EAPO_ROOT}/spatial/VbapTable.cpp
    ${EAPO_ROOT}/spatial/LowFrequencyNormalizer.cpp
    ${EAPO_ROOT}/spatial/ObjectMixer.cpp
    ${EAPO_ROOT}/spatial/ObjectCapture.cpp
    ${EAPO_ROOT}/spatial/ObjectFeed.cpp
    ${EAPO_ROOT}/spatial/ObjectMetadata.cpp
    ${EAPO_ROOT}/runtime/ipc/SpatialBeacon.cpp
    ${EAPO_ROOT}/filters/DelayCommand.cpp
    ${EAPO_ROOT}/filters/DelayFilter.cpp
    ${EAPO_ROOT}/filters/DelayFilterFactory.cpp
    ${EAPO_ROOT}/filters/DeviceCommand.cpp
    ${EAPO_ROOT}/filters/DeviceFilterFactory.cpp
    ${EAPO_ROOT}/filters/ExpressionCommand.cpp
    ${EAPO_ROOT}/filters/ExpressionFilterFactory.cpp
    ${EAPO_ROOT}/filters/GraphicEQCommand.cpp
    ${EAPO_ROOT}/filters/GraphicEQFilter.cpp
    ${EAPO_ROOT}/filters/GraphicEQFilterFactory.cpp
    ${EAPO_ROOT}/filters/IfCommand.cpp
    ${EAPO_ROOT}/filters/IfFilterFactory.cpp
    ${EAPO_ROOT}/filters/IIRCommand.cpp
    ${EAPO_ROOT}/filters/IIRFilter.cpp
    ${EAPO_ROOT}/filters/IIRFilterFactory.cpp
    ${EAPO_ROOT}/filters/IncludeCommand.cpp
    ${EAPO_ROOT}/filters/IncludeFilterFactory.cpp
    ${EAPO_ROOT}/filters/LinkwitzTransformCommand.cpp
    ${EAPO_ROOT}/filters/LinkwitzTransformFilter.cpp
    ${EAPO_ROOT}/filters/LinkwitzTransformFilterFactory.cpp
    ${EAPO_ROOT}/filters/loudnessCorrection/LoudnessCorrectionCommand.cpp
    ${EAPO_ROOT}/filters/loudnessCorrection/LoudnessCorrectionFilterFactoryPosix.cpp
    ${EAPO_ROOT}/filters/PreampCommand.cpp
    ${EAPO_ROOT}/filters/PreampFilter.cpp
    ${EAPO_ROOT}/filters/DynamicsCommand.cpp
    ${EAPO_ROOT}/filters/DynamicsFilter.cpp
    ${EAPO_ROOT}/filters/PreampFilterFactory.cpp
    ${EAPO_ROOT}/filters/StageCommand.cpp
    ${EAPO_ROOT}/filters/StageFilterFactory.cpp
    ${EAPO_ROOT}/filters/VSTPluginCommand.cpp
    ${EAPO_ROOT}/filters/VSTChannelPlan.cpp
    ${EAPO_ROOT}/filters/VSTPluginFilterFactoryPosix.cpp
    ${EAPO_ROOT}/filters/graphicEq/GainCurveIterator.cpp
    ${EAPO_ROOT}/libHybridConv-0.1.1/libHybridConv_eapo.cpp
    ${EAPO_ROOT}/parser/NumericText.cpp
    ${EAPO_ROOT}/parser/LogicalOperators.cpp
    ${EAPO_ROOT}/parser/ParserExtensions.cpp
    ${EAPO_ROOT}/parser/EngineParser.cpp
    ${EAPO_ROOT}/parser/RegexFunctions.cpp
    ${EAPO_ROOT}/parser/RegistryFunctions.cpp
    ${EAPO_ROOT}/parser/StringOperators.cpp
    ${EAPO_ROOT}/runtime/concurrency/ParallelExecutor.cpp
    ${EAPO_ROOT}/runtime/concurrency/RealtimeFanOutPosix.cpp
    ${EAPO_ROOT}/runtime/ipc/SendRing.cpp
    ${EAPO_ROOT}/runtime/ipc/SendRingPosix.cpp
    ${EAPO_ROOT}/runtime/ipc/SendResampler.cpp
    ${EAPO_ROOT}/runtime/memory/AlignedMemory.cpp
    ${EAPO_ROOT}/services/logging/LoggingPosix.cpp
    ${EAPO_ROOT}/services/registry/InMemoryRegistry.cpp
    ${EAPO_ROOT}/services/registry/RegistrySettings.cpp
    ${EAPO_ROOT}/text/WideString.cpp
    ${EAPO_ROOT}/text/TextEncodingPosix.cpp
    ${EAPO_ROOT}/vst/ChunkBase64.h
    ${EAPO_ROOT}/vst/ChunkBase64.cpp
    ${EAPO_ROOT}/SubwooferRoutingCore/src/Compiler.cpp
    ${EAPO_ROOT}/SubwooferRoutingCore/src/Crossover.cpp
    ${EAPO_ROOT}/SubwooferRoutingCore/src/Graph.cpp
    ${EAPO_ROOT}/SubwooferRoutingCore/src/Json.cpp
    ${EAPO_ROOT}/SubwooferRoutingCore/src/Preset.cpp
    ${EAPO_ROOT}/SubwooferRoutingCore/src/Processor.cpp
    ${EAPO_ROOT}/SubwooferRoutingCore/src/StateCodec.cpp
    ${EAPO_ROOT}/SubwooferRoutingCore/src/Text.cpp
)

set(EAPO_ANDROID_VST_ISOLATED_DEFAULT OFF)
if(EXISTS "${EAPO_DEPS}/include/vst_audio.h" AND EXISTS "${EAPO_DEPS}/lib/libvst_audio_ffi.so")
    set(EAPO_ANDROID_VST_ISOLATED_DEFAULT ON)
endif()
option(EAPO_ANDROID_VST_ISOLATED "Enable the isolated vst-audio C ABI host" ${EAPO_ANDROID_VST_ISOLATED_DEFAULT})
if(EAPO_ANDROID_VST_ISOLATED)
    if(NOT EXISTS "${EAPO_DEPS}/include/vst_audio.h" OR NOT EXISTS "${EAPO_DEPS}/lib/libvst_audio_ffi.so")
        message(FATAL_ERROR "Run android/scripts/build-vst-audio.sh before enabling the isolated VST host")
    endif()
    add_library(vst_audio_ffi SHARED IMPORTED)
    # Rust's cdylib has no SONAME. Link by name so the APK does not retain a
    # dependency on this build machine's absolute dependency-prefix path.
    set_target_properties(vst_audio_ffi PROPERTIES
        IMPORTED_LOCATION "${EAPO_DEPS}/lib/libvst_audio_ffi.so"
        IMPORTED_NO_SONAME TRUE)
    list(APPEND EAPO_ENGINE_SOURCES
        ${EAPO_ROOT}/vst/isolated/IsolatedVstRuntime.cpp
        ${EAPO_ROOT}/vst/isolated/IsolatedVstHost.cpp
        ${EAPO_ROOT}/vst/isolated/StateCodec.h
        ${EAPO_ROOT}/vst/isolated/StateCodec.cpp
        ${EAPO_ROOT}/vst/isolated/EditSession.h
        ${EAPO_ROOT}/vst/isolated/EditSession.cpp
        ${EAPO_ROOT}/vst/isolated/PluginFile.h
        ${EAPO_ROOT}/vst/isolated/PluginFile.cpp
        ${EAPO_ROOT}/vst/isolated/PluginFolder.h
        ${EAPO_ROOT}/vst/isolated/PluginFolder.cpp
        ${EAPO_ROOT}/vst/isolated/QuantumAdapter.cpp
        ${EAPO_ROOT}/filters/IsolatedVstFilter.cpp)
endif()

option(EAPO_VST_WINE_HOST "Enable the Wine engine host for Windows VST plug-ins" ON)
if(EAPO_VST_WINE_HOST)
    list(APPEND EAPO_ENGINE_SOURCES
        ${EAPO_ROOT}/filters/WineHostVstFilter.cpp
        ${EAPO_ROOT}/vst/winehost/GuestPath.cpp
        ${EAPO_ROOT}/vst/winehost/HostEditClient.cpp
        ${EAPO_ROOT}/vst/winehost/Runtime.cpp)
    if(NOT EAPO_ANDROID_VST_ISOLATED)
        list(APPEND EAPO_ENGINE_SOURCES
            ${EAPO_ROOT}/vst/isolated/PluginFile.cpp
            ${EAPO_ROOT}/vst/isolated/QuantumAdapter.cpp)
    endif()
endif()

add_library(eapoxt_engine SHARED ${EAPO_ENGINE_SOURCES})
if(EAPO_VST_WINE_HOST)
    target_compile_definitions(eapoxt_engine PRIVATE EAPO_VST_WINE_HOST)
endif()
if(EAPO_ANDROID_VST_ISOLATED)
    target_compile_definitions(eapoxt_engine PRIVATE EAPO_VST_ISOLATED)
    target_link_libraries(eapoxt_engine PRIVATE vst_audio_ffi)
endif()
target_compile_definitions(eapoxt_engine PRIVATE MUP_USE_WIDE_STRING)
target_compile_options(eapoxt_engine PRIVATE -Wall -Wextra -ffp-contract=fast)
target_include_directories(eapoxt_engine PUBLIC
    ${EAPO_ROOT}
    ${EAPO_ROOT}/SubwooferRoutingCore/include
    ${EAPO_DEPS}/include
    ${EAPO_DEPS}/include/muparserx/parser
)
target_link_directories(eapoxt_engine PRIVATE ${EAPO_DEPS}/lib)
target_link_libraries(eapoxt_engine PRIVATE fftw3_threads fftw3 sndfile muparserx)
if(ANDROID)
    target_link_directories(eapoxt_engine PRIVATE ${EAPO_ANDROID_SYSROOT_LIB})
    target_link_libraries(eapoxt_engine PRIVATE android log)
    target_link_options(eapoxt_engine PRIVATE -Wl,-z,max-page-size=16384)
else()
    target_link_libraries(eapoxt_engine PRIVATE Threads::Threads ${CMAKE_DL_LIBS})
endif()

function(eapo_android_test target)
    add_executable(${target} ${ARGN})
    target_compile_definitions(${target} PRIVATE MUP_USE_WIDE_STRING)
    target_compile_options(${target} PRIVATE -Wall -Wextra -ffp-contract=fast
        -include ${EAPO_ROOT}/Tests/AndroidTestCompat.h)
    target_include_directories(${target} PRIVATE
        ${CMAKE_CURRENT_LIST_DIR}/compat
        ${EAPO_ROOT}
        ${EAPO_ROOT}/SubwooferRoutingCore/include
        ${EAPO_DEPS}/include
        ${EAPO_DEPS}/include/muparserx/parser
    )
    target_link_libraries(${target} PRIVATE eapoxt_engine)
    if(ANDROID)
        target_link_directories(${target} PRIVATE ${EAPO_ANDROID_SYSROOT_LIB})
        target_link_options(${target} PRIVATE -Wl,-z,max-page-size=16384)
    endif()
endfunction()

if(EAPO_VST_WINE_HOST)
    set(WINEHOST_TEST_NATIVE_DIR "${CMAKE_CURRENT_BINARY_DIR}/winehost-test-native")
    add_executable(WineHostTestServer ${EAPO_ROOT}/Tests/WineHostTests/StandInServer.c)
    add_executable(WineHostTestLauncher ${EAPO_ROOT}/Tests/WineHostTests/StandInLauncher.c)
    set_target_properties(WineHostTestServer PROPERTIES
        OUTPUT_NAME "libvst_wineserver.so"
        RUNTIME_OUTPUT_DIRECTORY "${WINEHOST_TEST_NATIVE_DIR}")
    set_target_properties(WineHostTestLauncher PROPERTIES
        OUTPUT_NAME "libvst_wine.so"
        RUNTIME_OUTPUT_DIRECTORY "${WINEHOST_TEST_NATIVE_DIR}")
    foreach(target WineHostTestServer WineHostTestLauncher)
        target_compile_options(${target} PRIVATE -Wall -Wextra)
        target_include_directories(${target} PRIVATE ${EAPO_ROOT})
        if(ANDROID)
            target_link_options(${target} PRIVATE -Wl,-z,max-page-size=16384)
        endif()
    endforeach()
    eapo_android_test(WineHostTests
        ${CMAKE_CURRENT_LIST_DIR}/AndroidAllocationGate.cpp
        ${EAPO_ROOT}/Tests/WineHostTests/HostEditClientTests.cpp
        ${EAPO_ROOT}/Tests/WineHostTests/WineHostTests.cpp)
    target_compile_definitions(WineHostTests PRIVATE
        EAPO_WINEHOST_TEST_SERVER="$<TARGET_FILE:WineHostTestServer>"
        EAPO_WINEHOST_TEST_LAUNCHER="$<TARGET_FILE:WineHostTestLauncher>")
    add_dependencies(WineHostTests WineHostTestServer WineHostTestLauncher)
endif()

# The program the app's native library folder carries under two names. It
# starts Wine and its server through the GNU loader that
# android/scripts/build-vst-runtime.sh puts beside it.
if(ANDROID AND EAPO_VST_WINE_HOST)
    set(VST_NATIVE_DIR "${CMAKE_CURRENT_BINARY_DIR}/vst-native")
    add_executable(VstWineLauncher ${EAPO_ROOT}/android/winehost/launcher.c)
    set_target_properties(VstWineLauncher PROPERTIES
        C_STANDARD 11
        OUTPUT_NAME "libvst_wine.so"
        RUNTIME_OUTPUT_DIRECTORY "${VST_NATIVE_DIR}")
    target_compile_options(VstWineLauncher PRIVATE -Wall -Wextra -Werror)
    target_link_options(VstWineLauncher PRIVATE -Wl,-z,max-page-size=16384)
    add_custom_command(TARGET VstWineLauncher POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E copy "$<TARGET_FILE:VstWineLauncher>" "${VST_NATIVE_DIR}/libvst_wineserver.so"
        VERBATIM)
endif()

# audit #669 TD-171: Include DSP and command tests that need only the portable
# engine. Exclude Windows path security, endpoint-volume loudness correction
# and the in-process VST host, its edit server and VST3 SDK fixtures.
set(HYBRID_CONV_TEST_SOURCES
    ${EAPO_ROOT}/Tests/HybridConvTests/HybridConvTests.cpp
    ${EAPO_ROOT}/Tests/HybridConvTests/AllPassTests.cpp
    ${EAPO_ROOT}/Tests/HybridConvTests/SubwooferRoutingCodecTests.cpp
    ${EAPO_ROOT}/Tests/HybridConvTests/SubwooferRoutingCommandTests.cpp
    ${EAPO_ROOT}/Tests/HybridConvTests/SubwooferRoutingCompilerTests.cpp
    ${EAPO_ROOT}/Tests/HybridConvTests/SubwooferRoutingEngineTests.cpp
    ${EAPO_ROOT}/Tests/HybridConvTests/SubwooferRoutingJsonTests.cpp
    ${EAPO_ROOT}/Tests/HybridConvTests/SubwooferRoutingProcessorTests.cpp
    ${EAPO_ROOT}/Tests/HybridConvTests/BiQuadKernelTests.cpp
    ${EAPO_ROOT}/Tests/HybridConvTests/BiQuadCommandTests.cpp
    ${EAPO_ROOT}/Tests/HybridConvTests/ChannelCommandTests.cpp
    ${EAPO_ROOT}/Tests/HybridConvTests/CommonLogicTests.cpp
    ${EAPO_ROOT}/Tests/HybridConvTests/ConvolutionCommandTests.cpp
    ${EAPO_ROOT}/Tests/HybridConvTests/MultiConvolutionTests.cpp
    ${EAPO_ROOT}/Tests/HybridConvTests/ParallelConvolutionTests.cpp
    ${EAPO_ROOT}/Tests/HybridConvTests/CopyCommandTests.cpp
    ${EAPO_ROOT}/Tests/HybridConvTests/SendCommandTests.cpp
    ${EAPO_ROOT}/Tests/HybridConvTests/DelayCommandTests.cpp
    ${EAPO_ROOT}/Tests/HybridConvTests/DelayFilterTests.cpp
    ${EAPO_ROOT}/Tests/HybridConvTests/DeviceCommandTests.cpp
    ${EAPO_ROOT}/Tests/HybridConvTests/ExpressionCommandTests.cpp
    ${EAPO_ROOT}/Tests/HybridConvTests/EffectCommandTests.cpp
    ${EAPO_ROOT}/Tests/HybridConvTests/EffectFilterTests.cpp
    ${EAPO_ROOT}/Tests/HybridConvTests/FilterFactoryRegistryTests.cpp
    ${EAPO_ROOT}/Tests/HybridConvTests/GraphicEQCommandTests.cpp
    ${EAPO_ROOT}/Tests/HybridConvTests/HilbertVelvetTests.cpp
    ${EAPO_ROOT}/Tests/HybridConvTests/DitherTests.cpp
    ${EAPO_ROOT}/Tests/HybridConvTests/SilentChannelTests.cpp
    ${EAPO_ROOT}/Tests/HybridConvTests/IfCommandTests.cpp
    ${EAPO_ROOT}/Tests/HybridConvTests/IIRCommandTests.cpp
    ${EAPO_ROOT}/Tests/HybridConvTests/IncludeCommandTests.cpp
    ${EAPO_ROOT}/Tests/HybridConvTests/StageCommandTests.cpp
    ${EAPO_ROOT}/Tests/HybridConvTests/VSTPluginCommandTests.cpp
    ${EAPO_ROOT}/Tests/HybridConvTests/VSTChannelPlanTests.cpp
    ${EAPO_ROOT}/Tests/HybridConvTests/NumericTextTests.cpp
    ${EAPO_ROOT}/Tests/HybridConvTests/ParserPreampTests.cpp
    ${EAPO_ROOT}/Tests/HybridConvTests/DynamicsTests.cpp
    ${EAPO_ROOT}/Tests/HybridConvTests/ParserTests.cpp
)
eapo_android_test(HybridConvTests ${HYBRID_CONV_TEST_SOURCES})

# audit #669 TD-171: Include portable engine and header-only tests plus the
# POSIX adapters. Exclude Windows APO/device registration, registry, ACLs,
# named pipes and mappings, CPU placement, power services and benchmarks.
# SpatialBeacon.cpp builds here, but SpatialBeaconTests needs Win32 mappings.
set(ENGINE_ORCHESTRATION_TEST_SOURCES
    ${CMAKE_CURRENT_LIST_DIR}/AndroidAllocationGate.cpp
    ${CMAKE_CURRENT_LIST_DIR}/ConfigWatcherPosixTests.cpp
    ${EAPO_ROOT}/Tests/EngineOrchestrationTests/CaptureEngineTests.cpp
    ${EAPO_ROOT}/Tests/EngineOrchestrationTests/ChannelInheritanceTests.cpp
    ${EAPO_ROOT}/Tests/EngineOrchestrationTests/ConfigLoadTests.cpp
    ${EAPO_ROOT}/Tests/EngineOrchestrationTests/EngineOrchestrationTests.cpp
    ${EAPO_ROOT}/Tests/EngineOrchestrationTests/EngineRoutingTests.cpp
    ${EAPO_ROOT}/Tests/EngineOrchestrationTests/DitherEngineTests.cpp
    ${EAPO_ROOT}/Tests/EngineOrchestrationTests/SilentChannelEngineTests.cpp
    ${EAPO_ROOT}/Tests/EngineOrchestrationTests/BlockTimingTests.cpp
    ${EAPO_ROOT}/Tests/EngineOrchestrationTests/FanOutGovernorTests.cpp
    ${EAPO_ROOT}/Tests/EngineOrchestrationTests/NewChannelTests.cpp
    ${EAPO_ROOT}/Tests/EngineOrchestrationTests/ProcessorFloorGovernorTests.cpp
    ${EAPO_ROOT}/Tests/EngineOrchestrationTests/RealtimeFanOutTests.cpp
    ${EAPO_ROOT}/Tests/EngineOrchestrationTests/RealLatencyTests.cpp
    ${EAPO_ROOT}/Tests/EngineOrchestrationTests/SendResamplerTests.cpp
    ${EAPO_ROOT}/Tests/EngineOrchestrationTests/posix/SendRingPosixTests.cpp
    ${EAPO_ROOT}/Tests/EngineOrchestrationTests/SpatialObjectTests.cpp
)
eapo_android_test(EngineOrchestrationTests ${ENGINE_ORCHESTRATION_TEST_SOURCES})

eapo_android_test(AudioRegressionTests
    ${EAPO_ROOT}/Tests/AudioRegressionTests/AudioRegressionTests.cpp)

eapo_android_test(QuantumAdapterTests
    ${CMAKE_CURRENT_LIST_DIR}/AndroidAllocationGate.cpp
    ${EAPO_ROOT}/vst/isolated/QuantumAdapter.cpp
    ${EAPO_ROOT}/Tests/IsolatedVstTests/QuantumAdapterTests.cpp)
target_compile_definitions(QuantumAdapterTests PRIVATE EAPO_QUANTUM_ADAPTER_TEST_MAIN)

add_executable(EditWireTests
    ${EAPO_ROOT}/Editor/widgets/cards/VstEditorExchange.cpp
    ${EAPO_ROOT}/Tests/WineHostTests/EditWireTests.cpp
    ${EAPO_ROOT}/Tests/WineHostTests/VstEditorExchangeTests.cpp)
target_compile_options(EditWireTests PRIVATE -Wall -Wextra
    -include ${EAPO_ROOT}/Tests/AndroidTestCompat.h)
target_include_directories(EditWireTests PRIVATE ${CMAKE_CURRENT_LIST_DIR}/compat ${EAPO_ROOT})
if(ANDROID)
    target_link_options(EditWireTests PRIVATE -Wl,-z,max-page-size=16384)
endif()

add_executable(PluginFolderTests
    ${EAPO_ROOT}/services/logging/LoggingPosix.cpp
    ${EAPO_ROOT}/text/WideString.cpp
    ${EAPO_ROOT}/vst/isolated/PluginFile.cpp
    ${EAPO_ROOT}/vst/isolated/PluginFolder.cpp
    ${EAPO_ROOT}/vst/isolated/IsolatedVstRuntime.cpp
    ${EAPO_ROOT}/Tests/PluginFolderTests/PluginFolderTests.cpp)
target_compile_options(PluginFolderTests PRIVATE -Wall -Wextra
    -include ${EAPO_ROOT}/Tests/AndroidTestCompat.h)
target_include_directories(PluginFolderTests PRIVATE ${CMAKE_CURRENT_LIST_DIR}/compat ${EAPO_ROOT})
if(ANDROID)
    target_link_options(PluginFolderTests PRIVATE -Wl,-z,max-page-size=16384)
else()
    target_link_libraries(PluginFolderTests PRIVATE Threads::Threads)
endif()

if(EAPO_ANDROID_VST_ISOLATED)
    eapo_android_test(IsolatedVstTests
        ${CMAKE_CURRENT_LIST_DIR}/AndroidAllocationGate.cpp
        ${EAPO_ROOT}/Tests/IsolatedVstTests/QuantumAdapterTests.cpp
        ${EAPO_ROOT}/Tests/IsolatedVstTests/IsolatedVstTests.cpp
        ${EAPO_ROOT}/Tests/IsolatedVstTests/PluginFolderTests.cpp)
    target_compile_definitions(IsolatedVstTests PRIVATE EAPO_VST_TEST_PREFIX="${EAPO_DEPS}")
    target_link_libraries(IsolatedVstTests PRIVATE vst_audio_ffi)
endif()
