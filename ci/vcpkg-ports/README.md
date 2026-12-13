# vcpkg オーバーレイポート

Windows の CI (`build.yml` / `release.yml`) が `--overlay-ports` で使う、
版を固定した vcpkg ポート。

## libarchive

- 元: microsoft/vcpkg の `ports/libarchive` (commit
  `72adbfe37c8d10cc4497baa358469ab0908482a1`、3.8.9 のポート)。
- 変更点:
  - `vcpkg.json` の `version` を 3.8.11 にした。
  - `portfile.cmake` の `SHA512` を GitHub のタグアーカイブ
    `https://github.com/libarchive/libarchive/archive/v3.8.11.tar.gz` のものにした。
  - `fix-buildsystem.patch` / `fix-deps.patch` を 3.8.11 のソースに当たるよう
    作り直した (内容は元のパッチと同じ。3.8.9 → 3.8.11 で周辺の
    CMakeLists.txt が変わったため、3-way マージで位置を合わせた)。

### 版を上げるとき

1. vcpkg 公式に新しい版のポートがあれば、それをそのままコピーする。
2. 無ければこのポートの `version` と `SHA512` を書き換え、パッチが新しい
   ソースに順に当たるか (`git apply`) を確かめる。当たらなければ作り直す。
3. `.github/workflows/build.yml` / `release.yml` の `LIBARCHIVE_VERSION` /
   `LIBARCHIVE_SHA256` (macOS / Linux 用の `.tar.xz` のハッシュ) も同じ版にする。
