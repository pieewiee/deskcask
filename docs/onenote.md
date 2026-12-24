# OneNote

[← Back to the README](../README.md)

## OneNote rendering

A blank OneNote window with only the search field visible can occur when Wine fails to initialize Direct2D effects. The OneNote build adds Wine's Atlas, Tile and 3D Transform registrations, supports clearing effect inputs, and handles blend nodes that need no draw information. The Atlas, Tile and 3D Transform effects themselves are not drawn, so a few areas can stay black.

The launcher selects the patched built-in Direct2D library for OneNote. [PowerPoint uses the same one](word-excel-powerpoint.md#theme-backgrounds-and-effects). The other Office apps keep the native override. On Wayland, the patched compositor integration keeps notebook and page lists above the background. On X11 the lists or page can still appear black. Native Wayland may behave differently when minimizing or restoring a window.

The full `./setup.sh wayland` step includes the fix. On an existing installation with a prepared Wine build tree, close Office and run `./setup.sh onenote` to rebuild only this component. The build verifies the pinned [Wine sources](https://github.com/wine-mirror/wine/tree/2ec53b8025b1e2575fa0a7e48c5e5626eedff337/dlls/d2d1) against `patches/d2d1-onenote.sha256`, applies the two patches `d2d1-onenote.diff` and `d2d1-effects.diff` in a temporary directory, and preserves the original library as `d2d1.dll.orig`.

To compare launch modes, exit OneNote completely between runs. Use `MS365_WAYLAND=0 ./ms365 run onenote` to keep the Direct2D fix on XWayland. Use `MS365_ONENOTE_FIX=0 ./ms365 run onenote` to select the previous graphics settings. Verify the ribbon, both lists and page contents after opening a notebook and resizing the window.

## OneNote search and startup crashes

The notebook indexer can crash shortly after opening a notebook when Wine cannot activate [Windows.Data.Text.WordsSegmenter](https://learn.microsoft.com/en-us/uwp/api/windows.data.text.wordssegmenter). The local `ms365text.dll` provides word boundaries and UTF-16 offsets in memory. It keeps indexing enabled. It uses basic Unicode character classes for all languages, so dictionary segmentation, alternate forms and some punctuation can differ from Windows.

`./setup.sh all` builds the DLL. The first OneNote launch installs it in the Office prefix and registers the WinRT class for that prefix. Other apps in this prefix can also request the class. To upgrade an existing installation, close OneNote and run the following commands.

```sh
./setup.sh text
./ms365 test-text
./ms365 run onenote
```

The integration test refreshes the registration, activates the class through Wine and checks synthetic text, including German words, combining accents and UTF-16 offsets after an emoji. It does not open a notebook. Check notebook sync and try a search after the index has had time to build.
