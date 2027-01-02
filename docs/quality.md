# Release checks and integration

Keep one topic per branch, review the final diff and squash related fixes into a single commit when merging. Parallel work should use isolated checkouts. One hardware coordinator holds the device lock. CI never gets USB access, Wi-Fi credentials, household identifiers, SD contents, personal media or captures.

## Before updating the kit

1. Update the release tags in `bootstrap.py`, their digests in `downloads.sha256` and the public build commits in `verify_kit.py` (`CORE_BUILD` for ESP, `FAP_BUILD` for Flipper). Each archive must report the pinned source revision and target for its build. A squash merge may have a different commit ID. Compare the firmware source trees before tagging.
2. Confirm the repository, commit, public CI job and target profile. Verify the app and board bytes against trusted build output before updating the release pins. Device logs and backups stay outside checkout folders.
3. Run the tests below. The development kit workflow repeats them when inputs change. Its only GitHub permission is read access to repository contents. Review workflow changes before merging.
4. Exercise the relevant user flow across repositories. Include success, permission denial, interruption, recovery and an incompatible version. Treat an emulator, browser, test harness and physical TV as distinct evidence.
5. Retest the public artifacts on identified hardware when available. Document limits in [results](results.md) and preserve the previous download and recovery paths.

```sh
python3 -m unittest test_bootstrap test_kit_quality
python3 -m unittest discover -s installer
python3 verify_kit.py
```

The first two commands use fixtures and mocks. The third downloads each pinned asset once from GitHub Releases. For an offline audit use `python3 verify_kit.py --offline DIRECTORY` with all files named in [the lock](../downloads.sha256) in one directory. The auditor never opens a serial port, installs an app or executes downloaded binaries.

| Check | What a pass establishes |
| --- | --- |
| Bootstrap | All board and firmware selections resolve. Bad checksums, interruption and oversized final downloads leave no published kit. Bad lock entries and duplicate paths fail. |
| ESP | Outer and inner file digests, build profile, CPU and flash headers, expected partitions, app image digest and all offsets match the installer. |
| Flipper | Both apps have ARM ELF headers and a Flipper manifest matching the name, f7 target and firmware API in each bundle. |
| Android TV | APK matches its pin, includes the main phone and TV entry points and notices, and passes checks for accidental hybrid modules and the CAF loader. The separate Android workflow verifies APK signing and asset bytes against source. |
| Integration | Use the [receiver tests](https://github.com/gl0wa/flippercast-receiver/actions), [SDK tests](https://github.com/gl0wa/flippercast-sdk/actions) and [catalogue checks](https://github.com/gl0wa/flippercast-catalog/actions) before combining versions. |

These checks cannot establish publisher trust, successful boot, controller compatibility or application egress at the network boundary. A change to both a release and its trusted pin needs independent review. Publish only aggregate evidence.
