# md4c (vendored)

Version 0.5.2, from https://github.com/mity/md4c (tag `release-0.5.2`).

Only the parser is vendored: `md4c.c`, `md4c.h`, `entity.c`, `entity.h`,
copied unmodified from `src/`. yamr does not use md4c's HTML renderer; it
writes its own HTML for Qt's rich-text engine (`src/MarkdownRenderer.cpp`).

MIT license: see `LICENSE.md`.
