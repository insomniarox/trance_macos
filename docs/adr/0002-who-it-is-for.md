# 2. macOS 15 or newer, Apple silicon, not signed with Apple

Decided 2026-12-31.

## Decision

- Only macOS 15 or newer, on Apple silicon. One build, one kind of card, and
  Core Audio's taps for listening to other apps, which came with macOS 14.2.
- No Apple developer account (99 dollars a year). The app is signed ad hoc,
  by nobody, which Apple silicon asks for at least.
- The app's name to macOS is `com.eoschaos.trance`, for good: permissions are
  kept under it.

## What follows

- macOS stops the first start. Whoever downloads Trance has to allow it in
  System Settings → Privacy & Security → *Open Anyway*.
- macOS knows an app signed ad hoc by its exact contents, so it may ask for
  the permission to listen again after an update.
- Without Apple's store there is nobody to turn down an undocumented call. One
  is used: which program a process works for, as Chromium and Firefox ask too.
  Safari's sound comes from a helper of macOS' that only it can put a name to.
  Should Apple take it out, Safari is listed by the helper's name.
