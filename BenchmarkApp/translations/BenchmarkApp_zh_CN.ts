<?xml version="1.0" encoding="utf-8"?>
<!DOCTYPE TS>
<TS version="2.1" language="zh_CN">
<context>
    <name>Bench</name>
    <message>
        <location filename="../BenchScenes.cpp" line="44"/>
        <source>%1 samples went over full scale. The loudest reached %2 dB.</source>
        <translation>%1 个采样值超过满刻度，最高达到 %2 dB。</translation>
    </message>
    <message>
        <location filename="../BenchScenes.cpp" line="47"/>
        <source>Lower the preamp by %1 dB or more.</source>
        <translation>将前置放大增益降低至少 %1 dB。</translation>
    </message>
    <message>
        <location filename="../BenchScenes.cpp" line="75"/>
        <source>%1 Hz, %2 channels, buffers of %3 samples (%4 ms)</source>
        <translation>%1 Hz，%2 个通道，每个缓冲区 %3 个采样（%4 ms）</translation>
    </message>
    <message>
        <location filename="../BenchScenes.cpp" line="88"/>
        <source>Time per buffer</source>
        <translation>每个缓冲区的处理时间</translation>
    </message>
    <message>
        <location filename="../BenchScenes.cpp" line="89"/>
        <source>limit %1 ms</source>
        <translation>时限 %1 ms</translation>
    </message>
    <message>
        <location filename="../BenchScenes.cpp" line="100"/>
        <source>Average time</source>
        <translation>平均耗时</translation>
    </message>
    <message>
        <location filename="../BenchScenes.cpp" line="101"/>
        <source>Slowest time</source>
        <translation>最长耗时</translation>
    </message>
    <message>
        <location filename="../BenchScenes.cpp" line="102"/>
        <source>CPU, one core</source>
        <translation>CPU 单核占用</translation>
    </message>
    <message>
        <location filename="../BenchScenes.cpp" line="103"/>
        <source>Peak memory</source>
        <translation>内存峰值</translation>
    </message>
    <message>
        <location filename="../BenchScenes.cpp" line="106"/>
        <source>Delay</source>
        <translation>延迟</translation>
    </message>
    <message>
        <location filename="../BenchScenes.cpp" line="107"/>
        <location filename="../BenchWindow.cpp" line="337"/>
        <source>%1 samples</source>
        <translation>%1 个采样</translation>
    </message>
    <message>
        <location filename="../BenchScenes.cpp" line="111"/>
        <source>Peak output</source>
        <translation>输出峰值</translation>
    </message>
    <message>
        <location filename="../BenchScenes.cpp" line="117"/>
        <source>Loading the configuration</source>
        <translation>正在加载配置</translation>
    </message>
    <message>
        <location filename="../BenchScenes.cpp" line="123"/>
        <source>%1% (%2 s : %3 s)</source>
        <translation>%1%（%2 s : %3 s）</translation>
    </message>
    <message>
        <location filename="../BenchScenes.cpp" line="129"/>
        <source>Measuring the impulse response, %1%</source>
        <translation>正在测量脉冲响应，%1%</translation>
    </message>
    <message>
        <location filename="../BenchScenes.cpp" line="139"/>
        <source>The sound drops out</source>
        <translation>声音断续</translation>
    </message>
    <message>
        <location filename="../BenchScenes.cpp" line="141"/>
        <source>%1 of %2 buffers went over the limit of %3ms.</source>
        <translation>有 %1 个缓冲区（共 %2 个）的处理时间超过了 %3 ms 的时限。</translation>
    </message>
    <message>
        <location filename="../BenchScenes.cpp" line="146"/>
        <source>Choose a larger ASIO buffer in the application, or remove the filters that take long to process.</source>
        <translation>在应用程序中增大 ASIO 缓冲区，或移除处理耗时较长的滤波器。</translation>
    </message>
    <message>
        <location filename="../BenchScenes.cpp" line="147"/>
        <source>Remove the filters that take long to process, or replace them with lighter ones.</source>
        <translation>移除处理耗时较长的滤波器，或换用计算量较小的滤波器。</translation>
    </message>
    <message>
        <location filename="../BenchScenes.cpp" line="155"/>
        <source>It plays, with little time to spare</source>
        <translation>可以播放，但处理时间余量很少</translation>
    </message>
    <message>
        <location filename="../BenchScenes.cpp" line="157"/>
        <source>It barely fits within the limit of %1ms. In real playback the sound may drop out.</source>
        <translation>处理时间勉强控制在 %1 ms 的时限内。实际播放时可能出现声音断续。</translation>
    </message>
    <message>
        <location filename="../BenchScenes.cpp" line="165"/>
        <source>It plays without dropouts, but the output clips</source>
        <translation>播放时声音不会断续，但输出发生削波</translation>
    </message>
    <message>
        <location filename="../BenchScenes.cpp" line="170"/>
        <source>This configuration plays without dropouts</source>
        <translation>此配置播放时声音不会断续</translation>
    </message>
    <message>
        <location filename="../BenchScenes.cpp" line="171"/>
        <source>It fits well within the limit of %1ms.</source>
        <translation>处理时间远低于 %1 ms 的时限。</translation>
    </message>
    <message>
        <location filename="../BenchScenes.cpp" line="179"/>
        <source>Stopped at %1 of %2 seconds, so there is no verdict</source>
        <translation>测量在 %1 秒时停止，未完成预定的 %2 秒，因此无法判定</translation>
    </message>
    <message>
        <location filename="../BenchScenes.cpp" line="188"/>
        <location filename="../BenchScenes.cpp" line="200"/>
        <source>The configuration could not be read, so nothing can be measured</source>
        <translation>无法读取配置，无法测量</translation>
    </message>
    <message>
        <location filename="../BenchScenes.cpp" line="192"/>
        <source>Save the configuration in the Editor, then measure again.</source>
        <translation>在 Editor 中保存配置后重新测量。</translation>
    </message>
    <message>
        <location filename="../BenchScenes.cpp" line="204"/>
        <source>Correct that line in the Editor, save, then measure again.</source>
        <translation>在 Editor 中修正该行并保存，然后重新测量。</translation>
    </message>
    <message>
        <location filename="../BenchScenes.cpp" line="212"/>
        <source>The device was not found, so nothing can be measured</source>
        <translation>未找到设备，无法测量</translation>
    </message>
    <message>
        <location filename="../BenchScenes.cpp" line="214"/>
        <source>Connect the device, or choose another in the Editor and open the benchmark again.</source>
        <translation>连接设备，或在 Editor 中选择其他设备，然后重新打开基准测试。</translation>
    </message>
    <message>
        <location filename="../BenchScenes.cpp" line="222"/>
        <source>The impulse response is saved</source>
        <translation>脉冲响应已保存</translation>
    </message>
    <message>
        <location filename="../BenchScenes.cpp" line="226"/>
        <source>It was still sounding at %1 seconds and was cut there. To keep more, raise the limit under Conditions and save again.</source>
        <translation>到 %1 秒时仍有声音，已在该处截断。要保留更长的声音，在“测量条件”中提高时长上限后重新保存。</translation>
    </message>
    <message>
        <location filename="../BenchScenes.cpp" line="230"/>
        <source>To play it, add this line to a configuration:</source>
        <translation>要播放此脉冲响应，在配置中添加以下行：</translation>
    </message>
    <message>
        <location filename="../BenchScenes.cpp" line="231"/>
        <source>To play it, put the two saved files in the configuration folder and add this line to a configuration:</source>
        <translation>要播放此脉冲响应，将保存的两个文件放入配置文件夹，并在配置中添加以下行：</translation>
    </message>
    <message>
        <location filename="../BenchScenes.cpp" line="240"/>
        <source>The record is saved as %1</source>
        <translation>记录已保存为 %1</translation>
    </message>
    <message>
        <location filename="../BenchScenes.cpp" line="248"/>
        <source>The file could not be saved</source>
        <translation>无法保存文件</translation>
    </message>
    <message>
        <location filename="../BenchScenes.cpp" line="251"/>
        <source>Choose another folder and save again.</source>
        <translation>选择其他文件夹后重新保存。</translation>
    </message>
    <message>
        <location filename="../BenchWindow.cpp" line="202"/>
        <location filename="../BenchWindow.cpp" line="298"/>
        <source>Measure</source>
        <translation>测量</translation>
    </message>
    <message>
        <location filename="../BenchWindow.cpp" line="226"/>
        <source>Save impulse response...</source>
        <translation>保存脉冲响应...</translation>
    </message>
    <message>
        <location filename="../BenchWindow.cpp" line="227"/>
        <source>Save record...</source>
        <translation>保存记录...</translation>
    </message>
    <message>
        <location filename="../BenchWindow.cpp" line="238"/>
        <source>Conditions</source>
        <translation>测量条件</translation>
    </message>
    <message>
        <location filename="../BenchWindow.cpp" line="255"/>
        <source>Length</source>
        <translation>时长</translation>
    </message>
    <message>
        <location filename="../BenchWindow.cpp" line="257"/>
        <location filename="../BenchWindow.cpp" line="264"/>
        <source>%1 seconds</source>
        <translation>%1 秒</translation>
    </message>
    <message>
        <location filename="../BenchWindow.cpp" line="260"/>
        <source>Buffer</source>
        <translation>缓冲区</translation>
    </message>
    <message>
        <location filename="../BenchWindow.cpp" line="261"/>
        <location filename="../BenchWindow.cpp" line="335"/>
        <source>As the device asks (%1 samples)</source>
        <translation>按设备要求（%1 个采样）</translation>
    </message>
    <message>
        <location filename="../BenchWindow.cpp" line="262"/>
        <source>Impulse response up to</source>
        <translation>脉冲响应时长上限</translation>
    </message>
    <message>
        <location filename="../BenchWindow.cpp" line="298"/>
        <source>Stop</source>
        <translation>停止</translation>
    </message>
    <message>
        <location filename="../BenchWindow.cpp" line="535"/>
        <source>Save impulse response</source>
        <translation>保存脉冲响应</translation>
    </message>
    <message>
        <location filename="../BenchWindow.cpp" line="536"/>
        <source>WAV files (*.wav)</source>
        <translation>WAV 文件 (*.wav)</translation>
    </message>
    <message>
        <location filename="../BenchWindow.cpp" line="587"/>
        <source>Save record</source>
        <translation>保存记录</translation>
    </message>
    <message>
        <location filename="../BenchWindow.cpp" line="587"/>
        <source>JSON files (*.json)</source>
        <translation>JSON 文件 (*.json)</translation>
    </message>
</context>
<context>
    <name>TitleBar</name>
    <message>
        <location filename="../../Editor/widgets/TitleBar.cpp" line="120"/>
        <source>Restore</source>
        <translation>还原</translation>
    </message>
    <message>
        <location filename="../../Editor/widgets/TitleBar.cpp" line="120"/>
        <source>Maximize</source>
        <translation>最大化</translation>
    </message>
</context>
</TS>
