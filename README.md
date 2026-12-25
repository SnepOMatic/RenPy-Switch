## Description

Ren'Py 8.6.2 for Switch.
Initially based on https://github.com/greg6821-debug/RenpySwitch

Requires https://github.com/SnepOMatic/PyNX_python3_horizonOS_switch

Works with https://github.com/SnepOMatic/engine-picker

## Note!

This is a personal project and therefore carries no warrantee of
 - it working for you.
 - being based on any best practices.
 - being attributed correctly.

## Releases
Pushing a tag that ends in `-switch` (such as `8.6.2.1-switch`) builds and publishes `renpy_loader.nro` with GitHub Actions
(`.github/workflows/switch_release.yml`), and engine-picker offers it as an update. The build needs
the compiled Python once in a release of its own: see `ci/make_ci_deps.sh`.
