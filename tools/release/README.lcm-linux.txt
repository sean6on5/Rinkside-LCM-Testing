Legacy Classic for Linux
========================

A PC build of NHL Legacy (Xbox 360) for the Legacy Classic Mod: a fork of
RinkSide, with its own launcher. It holds NO game files: you need your own
dump of the game's disc (a raw .iso), or a folder with its files.

You need
- a 64-bit Linux from 2022 or newer (glibc 2.35: Ubuntu 22.04, Fedora 36,
  current SteamOS and Bazzite) and a Vulkan graphics driver
- Steam with any Proton installed (in Steam's library, search for "Proton"),
  or a recent wine with its 32-bit part (wine32 on Ubuntu and Debian), which
  unpacks the game's files. The game is a Windows program; the launcher runs
  it through the newest Proton it finds. Settings > Running on Linux shows
  which, and lets you pick another.
- about 10 GB free

1. Make Setup executable: chmod +x LegacyClassic-Setup-*.AppImage
   (or Properties > Permissions in your file manager), then open it. If it
   says FUSE is missing, install libfuse2, or start it with
   --appimage-extract-and-run.
2. Install page: pick the .iso (or Folder), then Install.
3. Mods page: add the Legacy Classic Mod folder.
4. Play. The first start takes longer while Proton sets itself up.

Steam Deck and TV PCs: do steps 1 to 3 in desktop mode, then in Steam choose
Add a Non-Steam Game and pick Legacy Classic. Don't force a compatibility tool
on it: the launcher is a Linux program and starts Proton itself.

Where things are
- Launcher: ~/.local/share/LegacyClassic/app
- Settings and saves: ~/.config/LegacyClassic
- The game's Proton prefix: ~/.local/share/LegacyClassic/prefix

It has no online play and no automatic updates: to update, run a newer Setup.
Your game, mods and saves stay. To remove it, delete those folders, the game
folder you installed into, and legacy-classic.desktop in
~/.local/share/applications and on your desktop.

This project is not affiliated with or endorsed by EA, Microsoft or the
RinkSide team. See THIRD-PARTY-NOTICES.txt.
