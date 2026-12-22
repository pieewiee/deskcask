# Security

## Report a vulnerability

Do not open a public issue. Open the Security tab of this repository on GitHub and choose **Report a vulnerability**. The report stays private between you and the maintainer until it is published.

Describe the problem, the affected file or command and the steps to reproduce it. Use invented data. Do not send mail contents, addresses, tokens, registry exports or files from `data/` or `backups/`.

There is one maintainer. Reports are handled as time permits, without a guaranteed response time. There is no bounty.

## Scope

In scope are the scripts, tools and patches in this repository. Examples are the launcher, the Outlook PDF and Teams helpers, backup and rollback, and memory errors in code that the patches add to Wine.

Report problems in other software to its own project: Microsoft Office to Microsoft, Wine to WineHQ, and GE-Proton, umu or office365_flake to their maintainers. If a pinned version here needs an update because of such a problem, a report is welcome.

Only the current state of the default branch is supported.

## Know the limits

- Wine is not a sandbox. Office and any macro, add-in or script in it run with the rights of your Linux user and can reach your files.
- Automatic Office updates are turned off and the build is pinned. Check regularly whether a newer build is needed.
- `data/prefix` and `backups/` can contain mail, documents and sign-in state. Treat both as secret.
