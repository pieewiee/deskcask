# Backup, upgrades and sources

[← Back to the README](../README.md)

## Backup and recovery

Save open documents and close all Office applications. Run maintenance as the desktop user on the host so the process check can see Wine. The launcher and maintenance tools also coordinate with a directory lock.

```sh
./ms365 backup
./ms365 backups
./ms365 rollback BACKUP_ID --yes
./ms365 repair
```

Each backup copies `data/prefix` under `backups/`, using copy-on-write where supported. The snapshot can contain private mail, settings and sign-in state. Treat it as sensitive. The runner, local extensions, external documents and files reached through symbolic links are outside the snapshot. Keep separate backups of those files as needed.

Rollback requires matching version pins, saves the current profile, then swaps directories atomically on Linux. Repair creates a backup and reruns the installer's post-install steps. Neither operation updates the runner. Backups remain on disk until you remove them.

## Test an upgrade

```sh
./ms365 testing init
cd testing
./setup.sh all
./setup.sh wayland
MS365_LANG=en-us MS365_PRODUCT=O365HomePremRetail ./ms365 install
./ms365 doctor
```

Use the same two values as in your main installation. The testing checkout does not take them over.

Testing starts from the last clean commit with its own runner and prefix. It has no production profile or local extensions. Desktop integration is disabled. To evaluate another Office build, append `--office-version 16.0.20625.20206` to the init command with the desired build number. Existing testing directories are preserved.

Before adopting an upgrade, open two apps together, drag a maximized window, release it during resize, reconnect at a different resolution and switch Outlook folders and ribbon tabs. Keep the existing installation until these checks pass. Promotion is manual.

## Maintaining the sources

- `versions.env` pins the Office build, GE-Proton, umu, Zig, the upstream installer and the Wine sources for OneNote. Update `downloads.sha256` alongside the four cached archives. Use a fresh checkout for runner changes. Check the Wine build tag and revalidate all patches.
- `./setup.sh upstream` fetches the pinned revision of [office365_flake](https://github.com/Tombert/office365_flake). Existing changes are preserved. Direct2D comes from the Fedora 45 Wine package, last checked with 11.23-1.fc45. Its version is not pinned and it has no checksum here. Fedora packages, Office downloads and the Steam runtime may change independently.
- `./ms365 test` runs offline shell checks, a monitor layout check and maintenance tests with disposable data. `./ms365 doctor` verifies local prerequisites and expected files. It does not open Office.
- Git ignores new files by default. Review each new source before adding an explicit exception to `.gitignore`. Never force-add a prefix, a backup, registry exports, logs, binaries or local configuration. Avoid `git clean -fdx` here because it would remove ignored user data.
