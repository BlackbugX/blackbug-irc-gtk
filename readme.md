# Blackbug.IRC (GTK) 🐞

**Blackbug.IRC** is the GTK desktop IRC client of **[blackbug.org](https://blackbug.org)** —
a modern, personality-packed IRC client built on a HexChat core, independent of
upstream HexChat. Binary: `blackbug-irc`.

It shares the Blackbug feature set with the flagship Blackbug.IRC Neo desktop
app, the web client (app.blackbug.org) and the mobile app.

## Features

- 🎨 **Colourful WHOIS** — a box-drawn `╭─ whois ─╮` profile tree
- 😀 **Emoticon → emoji** — `:)` → 🙂, `<3` → ❤️ (display-side; the wire stays ASCII)
- 🔔 **Mentions feed** — a bell that collects every highlight; click to jump back
- 🕗 **"While you were away"** catch-up recap after a long idle
- 🔒 **Encrypted saved logins** — server/ZNC passwords sealed at rest with your
  app-lock password (Argon2id + AES-256-GCM)
- 🖼️ **Link previews** — inline cards + large thumbnails for direct image links
- 😴 **Auto-away with personality** — a rotating 🐞 quote + the time
- ✍️ **Greentext + markdown** — a leading `>` greens the line, `*bold*`, `_italic_`
- ⌨️ **Quick switcher** — `Ctrl+P` fuzzy jump-to-channel
- 🪟 Frameless window with a line-icon titlebar, app-lock screen, themes

## Building

Requires GTK 2, GLib, OpenSSL and the usual build tools.

```sh
meson setup build
ninja -C build
sudo ninja -C build install
```

## Downloads

Prebuilt installers (`.deb`, `.rpm`, …) are published at
**[blackbug.org](https://blackbug.org)**.

Found a bug? Email **prostitute@live.com**.

---

<sub>
Blackbug.IRC is a fork of HexChat and carries its lineage:
X-Chat ("xchat") Copyright (c) 1998-2010 By Peter Zelezny.
HexChat ("hexchat") Copyright (c) 2009-2014 By Berke Viktor.
</sub>

<sub>
This program is released under the GPL v2 with the additional exemption
that compiling, linking, and/or using OpenSSL is allowed. You may
provide binary packages linked to the OpenSSL libraries, provided that
all other requirements of the GPL are met.
See file COPYING for details.
</sub>
