# Releasing

## Repository visibility

The repository can be public or private. Public is recommended for a general desktop tool:

- Anyone can download releases without a GitHub account.
- GitHub Actions minutes are not billed for public repositories.
- Issues and pull requests can be opened by users.

A private repository still supports Releases and Actions, but release downloads require authenticated collaborators and Actions consume the account's included minutes. A private repository can be made public later from Settings, General, Danger Zone, Change visibility; commit history, tags, and releases become visible at that point.

Before making the repository public, add a `LICENSE` file if reuse should be permitted. The packaging script includes `LICENSE` automatically when present.

## Packaging locally

Build and create the release archive:

```powershell
.\scripts\package.ps1 -Version v1.0.0
```

The script builds the Release target, stages `VolRoute.exe`, both README files, `LICENSE` if present, and `docs`, then writes:

```text
dist\VolRoute-v1.0.0-win-x64.zip
dist\VolRoute-v1.0.0-win-x64.zip.sha256
```

Pass `-SkipBuild` to package an existing Release executable.

## Publishing with GitHub Actions

`.github/workflows/release.yml` runs on every pushed tag matching `v*`. It builds the Release configuration, runs the unit tests, packages the archive, and publishes a GitHub Release with generated release notes.

Pushing a tag requires the tag to be created and pushed explicitly:

```powershell
git tag -a v1.0.0 -m "VolRoute v1.0.0"
git push origin v1.0.0
```

The workflow does not run the audio end-to-end tests because they need a desktop session and audio devices. Run `.\scripts\e2e.ps1` and `.\scripts\perf.ps1` locally before tagging.

## Publishing manually

Install GitHub CLI and authenticate, then create the release from the local archive:

```powershell
winget install GitHub.cli
gh auth login
.\scripts\package.ps1 -Version v1.0.0
gh release create v1.0.0 .\dist\VolRoute-v1.0.0-win-x64.zip .\dist\VolRoute-v1.0.0-win-x64.zip.sha256 --title "VolRoute v1.0.0" --notes-file release-notes.md
```

Alternatively, create the tag in the GitHub web interface and upload the zip and checksum file to the draft release.

## Release checklist

1. Run `.\scripts\build.ps1 -Configuration Release`.
2. Run `.\scripts\test.ps1 -Configuration Release`.
3. Run `.\scripts\e2e.ps1 -Configuration Release`; run with `-AllowAudioChanges` only when system volume changes are acceptable.
4. Optionally run `.\scripts\perf.ps1`.
5. Package with `.\scripts\package.ps1 -Version vX.Y.Z`.
6. Tag the commit and push the tag, or publish the release manually.
