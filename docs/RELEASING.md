# Versions and releases

The version is set in one place, `version` in `buildspec.json`. The DLL, the OBS Plugin Manager and the package name all take it from there.

Versions follow [Semantic Versioning](https://semver.org/): `MAJOR.MINOR.PATCH`.

| Change | Example |
|---|---|
| Bug fixes only | 0.1.0 → 0.1.1 |
| New features | 0.1.1 → 0.2.0 |
| First version considered stable | 1.0.0 |
| After 1.0.0, a change that breaks saved playlists or settings | 1.4.2 → 2.0.0 |

Versions below 1.0.0 are marked as pre-releases on GitHub.

## Making a release

1. On `dev`, set the new `version` in `buildspec.json`.
2. In `CHANGELOG.md`, move the entries from **Unreleased** to a section such as `## [0.2.0] - 2027-01-15`, and update the links at the bottom.
3. Go through the [manual test checklist](USER_GUIDE.md#manual-test-checklist) in OBS.
4. Merge `dev` into `main` with a pull request.
5. Tag the merged commit and push the tag:

   ```powershell
   git switch main
   git pull
   git tag -a v0.2.0 -m "PlayoutForge 0.2.0"
   git push origin v0.2.0
   ```

GitHub then builds, tests and packages that version, and creates a **draft** release with the ZIP, its checksum, the debug symbols and the changelog text. Try the ZIP in OBS, then publish the draft. The workflow stops if the tag, `buildspec.json` and `CHANGELOG.md` do not agree.

## Website

The site is in `website/`, and its docs pages are built from the Markdown files in `docs/`. To see it locally, run `npm install` and `npm run build` in `website/`, then serve the `_site` folder. It is published by the **Website** workflow when changes reach `main`. GitHub Pages has to be turned on once, under **Settings → Pages → Source → GitHub Actions**.
