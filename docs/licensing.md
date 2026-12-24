# Licensing and activation

[← Back to the README](../README.md)

Office licenses itself from the account you sign in with. The launcher selects this account-based mode (`LicensingNext`) in the registry of the prefix, because the older mode depends on the Windows Software Protection Platform, which Wine does not implement. Microsoft's servers decide whether the account has a subscription. What Office does here without a subscription has not been tested.

Office still calls the Software Protection Platform library `sppc.dll`. Many functions in Wine's version abort the program. The replacement comes from the [upstream project](https://github.com/Tombert/office365_flake), file `sppc/sppc.c`.

What it does:

- It stores the license files that the Office installer hands over, under `C:\ProgramData\ms365-spp` in the prefix, and answers questions about products and policies from these files.
- It reports the products as installed and not activated. No code path returns the status "licensed".
- It honors the grace period that Office's own license files define for a new installation, five days according to the source comments. The first use starts the timer. When the period is over, the right to run is refused.

What it does not do:

- It contains no keys or licenses, contacts no server and does not imitate an activation server.
- It refuses product keys and creates no installation IDs for offline activation. Volume license keys (MAK, KMS) do not work.

Some calls are placeholders that return success without doing anything. This includes the calls that start or confirm an activation. The local genuine check always answers "genuine", and the authentication result returns the data that Office passed in. None of them changes the license status described above.
