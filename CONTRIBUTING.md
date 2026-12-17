# Contributing

Bug reports, ideas and pull requests are welcome.

## Reporting a bug

Open an [issue](https://github.com/lakshitha1629/PlayoutForge/issues/new/choose) with the OBS and PlayoutForge versions, the steps to reproduce it and the OBS log. Remove stream keys and private links first. For security problems, follow [SECURITY.md](SECURITY.md) instead.

## Branches

- `main` holds released code.
- `dev` holds work for the next version. Start your branch from `dev` and open the pull request against `dev`.

## Making a change

1. Build the plugin and run the tests as described in [docs/BUILDING.md](docs/BUILDING.md).
2. Keep logic that does not need OBS or Qt in `src/core` and cover it with a unit test in `tests/unit/core`.
3. Format C++ with the `.clang-format` in the repository.
4. Put text that users see in `data/locale/en-US.ini`.
5. Try the change in OBS. A portable copy of OBS keeps your own scenes safe.
6. Add a line under **Unreleased** in `CHANGELOG.md` if users will notice the change.

The build on GitHub treats compiler warnings as errors.

## Code layout

| Folder | Contents |
|---|---|
| `src/core`, `include` | Playlist, schedule, settings and retry logic, without OBS or Qt |
| `src` | OBS sources, the dock, the Manager and the Stream Guardian |
| `data/locale` | Text shown to users |
| `tests` | Unit tests |
| `website` | The project website |

By contributing you agree that your work is licensed under GPL-2.0-or-later.
