# Flathub Submission Checklist

Updated 2026-12-31. App-specific handoff only: the generic submission
mechanics (Flathub repo request flow, BuildBot, review criteria) are
upstream's to explain; start at
[https://docs.flathub.org/docs/for-app-authors/submission](https://docs.flathub.org/docs/for-app-authors/submission).
The in-repo manifest (`io.github.virinvictus.framework.yml`) is the
single source; the Flathub repo (not yet created) will carry its copy.

## Where this stands

- **Validation: done, in-tree.** The manifest parses
  (`flatpak-builder --show-manifest` emits normalized JSON; this
  checks syntax and module structure, it builds nothing);
  `appstreamcli validate --no-net` and `desktop-file-validate` pass;
  the permissions audit (roadmap Phase 15) found finish-args already
  tight.
- **Local build: done, reproducible.** The full
  `org.gnome.Platform//50` build runs locally (the v1.0.12 sweep
  rebuilt it for the DjVuLibre 3.5.30 pin and launched the app on a
  real document), and CI's required check compiles the same sources
  natively every push.
- **Submission: not started.** No Flathub repository exists yet
  (`github.com/flathub/io.github.virinvictus.framework` was never
  created; the request via the Flathub submission issue is step 1 of
  Submit below). Nothing on Flathub serves this app today.

## Already in the tree (no action needed at submission time)

- Manifest is `type: git` + `tag:` + `commit:` on the GitHub repo;
  both ride every release commit (each release bumps them; they pin
  `v1.0.17` as of this update: `commit:` is the tagged commit, and
  flatpak-builder-lint requires the pair, #76), with
  `x-checker-data` on the framework git
  source (`^v[\d.]+$` tag pattern) and the MuPDF archive source
  (html checker against the mupdf.com archive index), so the Flathub
  bot proposes version bumps.
- Bundled dependency pins carry their provenance: MuPDF 1.28.2
  (matches what dev, CI, and the stress suite link) and DjVuLibre
  3.5.30 (the newest upstream, carrying the CVE-2025-53367 fix; the
  manifest documents the advisory disposition of the newer DoS-class
  advisories that have no upstream fix yet).
- `<screenshots>` block live with four real captures (Flathub prefers
  16:9; captures are 1500x980, and the metainfo note records the
  1500x844 recrop target: recrop only if review flags it).
- The schema post-install step runs inside the Flatpak build
  (`glib-compile-schemas` in the manifest's post-install), so the
  sandboxed app launches without extra setup.
- SVG icons stay gated to non-Flatpak builds
  (`if not get_option('flatpak')` in `data/icons/meson.build`):
  Flatpak's export step validates every hicolor icon with GdkPixbuf,
  and GdkPixbuf cannot parse SVGs here, so only the 128px PNG exports
  into a Flatpak build.

## Submit (when you do)

1. Request the Flathub repo:
   `github.com/flathub/io.github.virinvictus.framework` via the Flathub
   submission issue ("I have committed to the maintainer role").
2. Confirm the in-repo manifest's framework `tag:` matches the release
   you mean to ship (it matches the newest tag by construction), then
   copy the manifest into the new Flathub repo as the root manifest
   (Flathub convention: root manifest named after the app ID).
3. Re-run the local sanity sequence once, against the copy:
   `flatpak-builder --show-manifest io.github.virinvictus.framework.yml`
   (parse check; the command takes the manifest only), then the full
   build + launch smoke:
   `flatpak-builder --user --install --force-clean <builddir> io.github.virinvictus.framework.yml && flatpak run io.github.virinvictus.framework`
   against `org.gnome.Platform//50` / `org.gnome.Sdk//50`.
4. Open the submission PR in the Flathub repo. The automated bot
   (`flathub/buildbot`) builds all arches; first review covers the
   manifest cleanliness, screenshots, and the OARS rating (default, no
   objectionable content).
5. After approval: the `x-checker-data` sources propose future bumps;
   each release = flip the manifest `tag:` in the Flathub repo (a
   one-line PR) once CI is green here.

## Deliberately not done

- No `.flatpak` bundle assets on GitHub Releases: Flathub-first per
  decision (2026-09-15). Revisit only on real demand for non-Flathub
  binaries.
