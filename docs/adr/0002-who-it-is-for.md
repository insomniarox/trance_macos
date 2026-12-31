# 2. macOS 15 or newer, Apple silicon, not signed by Apple

Decided 2026-12-31.

## Decision

- Only macOS 15 or newer, on Apple silicon. One build, one kind of card, and
  Core Audio's taps for listening to other apps, which came with macOS 14.2.
- No Apple developer account (99 dollars a year). The app is signed with a
  certificate of our own, made on 2026-12-31 and good for 20 years.
- The app's name to macOS is `com.eoschaos.trance`, for good: permissions are
  kept under it.
- No track titles, nor their setting and key. macOS has no public way to ask
  whatever player is running what it plays.

## What follows

- macOS stops the first start. Whoever downloads Trance has to allow it in
  System Settings → Privacy & Security → *Open Anyway*.
- macOS keeps the permission to listen under the certificate, so an update
  isn't asked about again. Signed by nobody, an app is known by its exact
  contents, and every build was asked about anew. Tried with two builds.
- The key is in this repository's secrets, and with its password in the
  private trance-site repository, under `signing`. Whoever has it can sign an
  app that macOS takes for Trance. Lost, everyone is asked once more.
- Without Apple's store there is nobody to turn down an undocumented call. One
  is used: which program a process works for, as Chromium and Firefox ask too.
  Safari's sound comes from a helper of macOS' that only it can put a name to.
  Should Apple take it out, Safari is listed by the helper's name.
