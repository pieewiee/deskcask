# Word, Excel and PowerPoint

[← Back to the README](../README.md)

## Starting the apps

The launcher runs a second Office app in the existing prefix while retaining DXVK. It passes the Windows path of the app, so each launcher process ends together with its own app instead of waiting for the whole prefix. The defaults use XWayland for most apps, dark mode and reduced Office animations. OneNote prefers the patched native Wayland driver when available. The Wine patches address dragging maximized windows, panel placement, desktop resolution changes after an RDP reconnect and several Outlook compatibility issues.

## Charts and embedded objects

Word and PowerPoint edit the data of a chart in Excel, which runs as a second program. The two exchange it through interfaces that Office's own `CHART.DLL` passes on. `wine-fixes.reg` registers it, because the setup under Wine does not. The launcher imports the file on the next start.

Office also stores the data as a small file inside the document. Wine left the new part of such a file undefined when it grew, and Excel then rejected it. `ole32-storage.diff` fills it with zeros. On an existing build, close Office and run `./setup.sh automation`.

A script that opens the data with `ChartData.Activate` may see the window close again after a few seconds. Opening it with **Edit Data** works.

## Theme backgrounds and effects

PowerPoint draws recolored pictures, shadows, soft edges and transparent layers with Direct2D effects. Wine lacks most of them, so many themes had an empty background and some slides stayed blank. `d2d1-effects.diff` adds the color matrix, shadow, blur, composite and transform effects, layers with opacity and masks, and drawings that PowerPoint records first and plays back later. Once this library is built, the launcher selects it for PowerPoint. Word, Excel and Outlook keep the one from Fedora's Wine package.

Not everything is there. Glow is weaker than on Windows, dashed lines drawn with Direct2D look solid, and SVG documents are left out. Effects that Office brings along as its own shaders are skipped, and the picture is drawn without them.

`./setup.sh wayland` includes the library. On an existing build, close Office and run `./setup.sh onenote`, which builds the one library for both apps.

## Excel startup

If Excel reports “IOPL not enabled” when opening a workbook, check that the installed language folder under `Office16` contains `XLLEX.DLL`. On startup the launcher repairs the links to this file in `Office16` and the matching Data Model resources folder. Relative links work even when Proton cannot see a host path such as `/var/home`. Existing DLL files are preserved.

## PowerPoint Presenter View

On a dual-monitor desktop, starting a slide show from the editor can pause or exit with status 126. PowerPoint repeatedly tries to load the optional camera activity monitor from `mfsensorgroup.dll`. The launcher adds a PowerPoint-only fallback to the Wine search path. It reports camera activity monitoring as unsupported so Presenter View can continue. It does not provide camera support.

Run `./setup.sh powerpoint` on an existing installation, then restart PowerPoint. New installations include the fallback in `./setup.sh all`. To compare behavior, close PowerPoint and run `MS365_PPT_SENSOR_FIX=0 ./ms365 run powerpoint`.

## Embedded PowerPoint video

If a video briefly flashes and returns to its poster, Wine's Media Foundation mixer may be receiving a new frame while it is still processing the previous one. The patched `mf.dll` keeps one outstanding request per PowerPoint video sink and retries a refused frame when the sink asks for more input. Audio sinks and other applications retain their normal behavior. The presentation and embedded media stay unchanged.

With two monitors, Wine's default video presenter can choose the foreground window when the decoder has no display target. Its frames then alternate with PowerPoint's own output across the entire Presenter View. The patched `evr.dll` keeps those frames offscreen so PowerPoint controls both windows.

Further faults could freeze or garble an accelerated slide show:

- In Wine's video renderer, the media clock and the presenter thread could each hold the lock the other one needed. `mf-renderer-deadlock.diff` gives the renderer's event sink a lock of its own.
- PowerPoint waits at most 500 ms for a texture shared between its two windows. DXVK before 3.2 overflows that timeout, and Wine then waits forever. `win32u-keyed-mutex-timeout.patch` restores the timeout. It has no effect once the runner ships DXVK 3.2 or later.
- When the decoder refused a compressed sample for a moment, Wine's media session put it at the end of its queue, and new samples could overtake waiting ones. The decoder then lost its references and could show broken blocks until the next keyframe. `mf-powerpoint-video.diff` keeps the samples in order.
- PowerPoint pauses and resumes a video while it starts. On resume, Wine's media source dropped the requests that were still on their way, so the media session could wait forever for its first picture and the slide kept its still image. `mf-source-resume.diff` keeps those requests.

On an existing build, close Office, run `./setup.sh powerpoint-video` and restart PowerPoint. New builds include this step in `./setup.sh wayland`. With all fixes in place, slide shows use PowerPoint's accelerated renderer, except on computers with an NVIDIA card. There the driver can drop the Vulkan device during a slide show (`VK_ERROR_DEVICE_LOST` in the DXVK log), which freezes the picture, so the launcher keeps software rendering. DXVK 3.2.1 did not change that with driver 580.178.04. Software rendering drops frames whenever text fades in over a video. Earlier versions of the launcher set `DisableHardwareAcceleration=1` under `HKCU\Software\Microsoft\Office\16.0\PowerPoint\SlideShow`. The launcher removes that value once on the next launch and leaves later changes alone. Without the rebuilt files it still falls back to software rendering.

Test by advancing from the preceding slide with Presenter View enabled. Check for actual motion on the audience screen and a stable preview and notes on the presenter screen. The preview may display a still while the audience sees the video. A running playback timer alone does not confirm visible motion.

`./setup.sh test-video` checks pause, resume and packet order in Wine's media libraries with a generated clip and a temporary prefix. It does not start PowerPoint and does not cover the renderer. It needs `ffmpeg` with the libx264 or libopenh264 encoder and fails on a runner without the video patches.

For comparison, fully exit PowerPoint and run `MS365_PPT_VIDEO=0 ./ms365 run powerpoint` to skip the PowerPoint-specific video handling and first-run configuration. The other Wine fixes stay active. This preserves existing settings. To choose software rendering yourself, use PowerPoint's advanced display options or run `./ms365 exec reg add 'HKCU\Software\Microsoft\Office\16.0\PowerPoint\SlideShow' /v DisableHardwareAcceleration /t REG_DWORD /d 1 /f` with PowerPoint closed.
