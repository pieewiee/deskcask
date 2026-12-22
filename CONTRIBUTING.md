# Contributing to Deskcask

Small, focused pull requests are easiest to review. For larger changes, open an issue first. There is one maintainer, so an answer can take a while.

Do not submit product keys, ways around activation, Office files, registry exports, logs with personal data or code copied from Microsoft binaries.

## Test

```sh
./ms365 test
```

This runs offline shell, layout and maintenance tests with disposable data. It needs neither Office nor Wine. GitHub runs it for pull requests together with further checks from `.github/workflows/ci.yml`.

Test changes to Wine or to a helper with Office as well. Use a separate checkout with its own prefix, see "Test an upgrade" in the [README](README.md#test-an-upgrade). The other `test-` commands in `./setup.sh` and `./ms365` cover single components. Most of them need an installed prefix. Say in the pull request what you tested, on which desktop and graphics card, and what you did not test.

## Patches

Names start with the Wine module, followed by a short description, for example `winhttp-receive-state.patch`. The suffix decides how `setup.sh` uses the file:

- `*.patch` applies to the whole Wine tree with `patch -p1`. `./setup.sh wayland` and `./setup.sh winefix` pick up every such file. A module that is not built yet must be added to the `make` and install lists in `winefix`.
- `*.diff` applies to single files in a separate build. Each one is named in a function in `setup.sh`, such as `automation` or `powerpoint_video`.

Patch against the Wine source of the runner pinned in `versions.env`. Keep one problem per patch, and explain in a comment why the change is needed. If the fix is useful beyond Office, please offer it to [Wine](https://gitlab.winehq.org/wine/wine/-/wikis/Submitting-Patches) too.

Git ignores new files by default. Add an explicit exception to `.gitignore` for each new source file. Keep scripts and texts short and in plain English.

## License of contributions

Contributions are accepted under the license of the project, LGPL-2.1-or-later (inbound = outbound). By submitting a change you confirm that you may license it this way. Keep existing copyright notices, and name the source and license of code you took from elsewhere. There is no contributor agreement.
