# What's New in farman 1.3.0

This release focuses on security hardening. It fixes problems where a crafted archive,
folder name, and so on could delete or overwrite unintended files or run commands.

### File operations and symbolic links

- Permanent delete, copy, and move no longer follow symbolic links (and junctions on
  Windows). Delete removes only the link itself, and copy and move keep links as links.
  The same applies to moves across volumes.

### Extracting archives

- When a file with the same name already exists at the destination, farman now asks
  whether to overwrite, rename, or skip, the same as when copying. Previously it was
  replaced without asking.
- When you extract an archive downloaded from the web, the extracted files also get the
  download mark (quarantine on macOS, Mark of the Web on Windows). Opening an app or
  script inside shows the OS confirmation.
- File permissions are no longer restored exactly as stored in the archive. They are
  limited the same way as normally created files (setuid / setgid are not set). ACLs and
  file flags are not restored.
- Entries with a hard link pointing outside the destination, entries written through a
  link, and entries with names Windows cannot use (device names, names containing `:`,
  and so on) are not extracted and are reported as errors.
- Thumbnails and previews inside archives no longer load files that are too large.

### External apps and the terminal

- On Windows, the default "Terminal" (cmd.exe) and the PowerShell and Windows Terminal
  presets now open in the folder as the working folder instead of passing the folder
  name as a command. Settings saved with the old default or preset are migrated
  automatically.
- On Windows, when a .bat / .cmd file is used as an external app, file names containing
  characters that cmd.exe treats specially are not passed, and an error is shown.

### Auto-update

- The checksum of the downloaded update is always verified. If it cannot be verified,
  the installation is cancelled.
- On macOS, farman also checks that the update is signed with the official Developer ID
  and that it is a newer version.

### Plugins

- Bundled plugins are now loaded only from each OS's install location.
- The plugin list now shows only plugins from the official repositories.

### Importing settings and links in text

- When importing settings or external commands, farman shows the list of commands to be
  imported for confirmation. The external plugin permission and plugin folder are not
  imported; your current settings are kept.
- Links in release notes, What's New, tips, and the Markdown viewer open only for
  http / https / mailto. The Markdown viewer loads only images given by a path relative
  to the file's folder.

### Other

- HEIC / HEIF images can now be viewed on Windows. Previously the HEVC decoder was
  not bundled, and opening one showed an error.
- When dragging files from the file list to another app, the icon and file name are
  shown instead of the full path.
- The bundled libarchive is updated to 3.8.11 (all OSes).
- Creating an archive no longer includes special files such as FIFOs. If creating an
  archive fails, the partly written archive is not left behind.
