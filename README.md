# Undertow

A CLAP stereo delay for Windows and Linux with a recurrent audio network and an output layer that learns from incoming audio. It runs entirely inside the host.

![Undertow network view showing three processing stages and the stereo output](network.png)

## Install on Linux x86-64

1. Download the Linux ZIP from [GitHub Releases](https://github.com/Linus404/undertow/releases) and extract it.
2. Close your host, create `~/.clap` if necessary and copy `Undertow.clap` there.
3. Reopen the host, rescan plug-ins and insert **Undertow** as a stereo effect.

The binary requires glibc 2.35 or newer, libstdc++, libgcc_s, Cairo, X11 and Xext. The editor requires X11 embedding support.

## Install on Windows x64

1. Download the Windows ZIP from [GitHub Releases](https://github.com/Linus404/undertow/releases) and extract it.
2. Close the host. Copy `Undertow.clap` to `%LOCALAPPDATA%\Programs\Common\CLAP\`. Create the folder if needed.
3. Reopen your 64-bit CLAP host, rescan plug-ins and insert **Undertow** as a stereo audio effect.

The ZIP contains an unsigned plug-in. The Windows build was tested under Wine with the included CLAP test host. Native Windows Bitwig testing is still pending.

## Playing the effect

Select the track and Undertow in Bitwig. On Push 3 press **Device** and select **Layers**.

| Slot | Control | Effect |
|---|---|---|
| 1 | Pre-delay | Sets the first wet tap from one sample (shown as 0 ms) to 375 ms. Default 12 ms. |
| 2 | Memory | Increases feedback and tail length. |
| 3 | Scatter | Blends fixed taps with pitched and reversed fragments. Sine drive stays fixed. |
| 4 | Dry/Wet | 0% passes the original. 50% keeps the original plus the full return. 100% isolates the return. |
| 5 | Damping | Softens each repeat and the stereo return. Try 55% at high Memory. |
| 6 | Learn | Sets the size of trial updates. Zero holds the learned mix. |
| 7 | Variation | Sets the target difference from the factory echo and the penalty for repeated envelopes. |
| 8 | Tail | Targets the share of echo energy between input peaks. |

To hear the resampling alone, set Damping to zero, hold Memory fixed and sweep Scatter. Damping is a tone control. It starts at 45%.

## Online learning

Open **Learning** and play a repeating chord. Turn Variation up, then set Learn to zero when you like the result. To return to the original sound, keep Learn at zero and click **Reset weights**. Pausing the view only freezes the display.

![Learning tab with goal controls, six live weights and before and after loss](learning.png)

The six connections from C to the outputs adapt independently in two rows of three. All delays, connections inside A–C and feedback gains stay fixed during learning. The dry path is independent of learning. A CLAP state save includes the eight parameters and six accepted weights. The transient delay buffers, partial windows and score counters restart on load.

Every 50 bins of approximately 10 ms, each channel compares its current row with two silent trials on the same C signals. One coefficient is increased or decreased by up to 0.115 times Learn, rotating through the three coefficients. The sum of absolute weights per channel stays at or below 0.5278. Only a lower loss is accepted. The audible weights glide over roughly 20 ms. Channels with factory return power below −90 dBFS are skipped.

Each path includes the output tanh and Damping. The loss is evaluated before Dry/Wet. Before and After are means over the active channels for the last scored window. They compare candidates within that window. A new chord or knob movement changes the problem, so loss can rise between windows.

| Loss contribution | Measurement |
|---|---|
| Variation | Twice the squared error between the requested novelty (0 to 0.9) and one minus squared cosine similarity to the fixed echo. Polarity inversion alone earns no novelty. |
| Tail | 1.4 times squared error in the fraction of return energy during bins where dry power is about 12 dB below its decaying peak. This targets the spaces between notes rather than a decay time in seconds. |
| Level | 0.24 times squared natural log of the power ratio to the fixed echo. |
| Repetition | 0.12 times Variation times squared similarity of the two half-window RMS envelopes. |
| Periodicity | 0.05 times the sum of squared differences in normalized autocorrelation between input and echo at 2, 4 and 8 ms. This is a rough timbre and periodicity measure. It cannot recognize chords or judge consonance. |

The optimizer runs inside the audio processor with preallocated buffers. There is no training service or model download. All objectives are hand-designed proxies for sound characteristics.

## Reading the display

**Sound** shows both signals after the blend gains. Each lane holds 5.4 seconds of stereo RMS levels. Click a plot to pause the display, then open **Network**. Audio continues.

![Sound tab showing the original chord and the echo at the same time scale](sound.png)

Select a neuron to see its inputs and output. Orange indicates positive samples and blue indicates negative samples. Brightness uses 10 ms RMS. Signs and numerical values use the last sample in the interval. A loop arrow marks delayed self-feedback. The output column shows the echo before final damping and blend.

![Selected neuron with measured contributions, delay and activation](neuron.png)

## Signal path

- Six A neurons apply tanh to the input projections plus their delayed states. Memory sets the feedback gain up to 0.89.
- Eight B neurons combine pairs of delayed A signals. The taps start at Pre-delay with additional offsets of 0, 62.5 or 125 ms. Changes crossfade over 15 ms. The earliest pair keeps at least 20% of its unshifted signal even at full Scatter. Each tap mixes a fixed delay with two crossfaded read heads. These play at half speed, backwards, a fifth up or an octave up. Each unit applies sin(drive × sum) / √drive with drive fixed at 2.25.
- Six C neurons apply tanh to pairs of B outputs plus shorter feedback delays with gain up to 0.71. Two output nodes each combine three C signals and apply tanh. Dry/Wet controls the return level against the original.
- Damping adds one low-pass pole to each A and C feedback path and two to each wet output. Zero bypasses all poles. The network keeps running at both blend endpoints.

## Modules

- dsp/engine.hpp defines the processor interface and bounded trace queue. dsp/registry.hpp selects the implementation at build time.
- dsp/topology.hpp supplies connections to dsp/layered.hpp and ui/network.hpp. Changing layer sizes also requires updating the engine and graph layout.
- dsp/learning.hpp scores parallel mixes and updates the readout. ui/learning.hpp displays the last score and the six measured weights.
- dsp/resample.hpp implements a 32-tap windowed sinc reader. Faster taps filter the source before pitch shifting. Two filter phases cover the supported half-sample increments. The nonlinear stages run at the host rate and can still generate aliases.
- dsp/mix.hpp defines gain and filter calculations. plugin.cpp handles CLAP, automation, blending and persistence.
- ui/editor.hpp embeds the Linux X11 editor and ui/editor_win32.hpp embeds the Windows child window. The shared inspector and controls use Cairo on Linux and GDI+ on Windows.

## Build and test on Linux

Use g++ with C++20, pkg-config, Cairo with Xlib, X11 development headers and Xvfb. Use the CLAP 1.2.7 headers from [free-audio/clap](https://github.com/free-audio/clap). Place the include directory at vendor/clap/include or set CLAP_INCLUDE to the absolute directory containing clap/clap.h.

```sh
./build.sh
./tests/run.sh
clang-format --dry-run --Werror plugin.cpp dsp/*.hpp ui/*.hpp tests/*.cpp
```

The tests cover impulse response, delayed onset, rejection of aliasing on the octave path, learning, silence, weight bounds, learned state round trips, remote parameter order and X11 embedding. The build writes Undertow.clap locally. With the host closed, copy it into ~/.clap/ and reopen the host. WAV comparisons, vendor headers and binaries are ignored by Git.

## Cross-compile for Windows x64

Use the same CLAP headers as the Linux build. Put [LLVM-MinGW](https://github.com/mstorsjo/llvm-mingw/releases) with UCRT on your PATH. The release was built with LLVM-MinGW 20261215.

```sh
./build-windows.sh
cd build/windows
wine host.exe
```

The build produces `Undertow.clap` and a separate test host. Only the plug-in goes in the CLAP directory. The Windows editor uses Win32 and GDI+ supplied by the operating system. Both platforms store plug-in state as native doubles.

## License

[MIT](LICENSE). The CLAP headers are an external build dependency.
