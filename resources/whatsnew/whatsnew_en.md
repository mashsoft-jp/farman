# What's New in farman 1.2.2

This is a security release. We recommend updating soon.

### Viewing Markdown and release notes

- Fixed a problem where farman could try to read images located outside the document's
  folder (absolute paths, `file:`, network shares, and so on). On Windows, just viewing a
  crafted document could have caused a connection to a network share.
- The Markdown viewer still shows images given by a path relative to the file's folder.
