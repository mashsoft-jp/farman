cmake_minimum_required(VERSION 3.21)

# macOS の最小デプロイメントターゲット。未設定だと CMake はビルドホストの OS
# バージョンを minos として埋め込む。GitHub Actions の macos-latest が macOS 26
# になったことで minos 26.0 の .app が生成され、それ未満の macOS で
# 「このアプリケーションは macOS 26 以上で…」と言われて起動できなくなっていた。
# Qt 6.10 がサポートする範囲で広く動くよう明示的に下げる。project() より前に
# 設定する必要がある (コンパイラ検出に影響するため)。
if(APPLE AND NOT CMAKE_OSX_DEPLOYMENT_TARGET)
  set(CMAKE_OSX_DEPLOYMENT_TARGET "12.0" CACHE STRING "Minimum macOS deployment target")
endif()

project(farman VERSION 1.2.1 LANGUAGES CXX)

# Windows (vcpkg + MSBuild): 各ターゲットのビルド後に vcpkg が依存 DLL を出力先へ
# コピーする (applocal deps)。全プラグインが同じ plugins/viewers/ 出力先へ同じ
# uchardet.dll 等を並列にコピーするため、"The process cannot access the file
# because it is being used by another process" (exit code 32) で CI が失敗する
# ことがある。applocal ステップを直列化してこの競合を防ぐ。
set(X_VCPKG_APPLOCAL_DEPS_SERIALIZED ON)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_AUTOMOC ON)
set(CMAKE_AUTORCC ON)
set(CMAKE_AUTOUIC ON)

# Qt6Gui は optional dependency として WrapVulkanHeaders を探すが、farman は
# Vulkan を使わない (Qt の Vulkan サポート自体は wantsRhi=false の用途では不要)。
# 何もしないと configure ログに毎回
#   -- Could NOT find WrapVulkanHeaders (missing: Vulkan_INCLUDE_DIR)
# が出てノイジーなので、CMAKE_DISABLE_FIND_PACKAGE で find 自体を抑止する
# (Qt 側はその結果を見て該当機能を無効化するだけで実害はない)。
set(CMAKE_DISABLE_FIND_PACKAGE_WrapVulkanHeaders TRUE)

find_package(Qt6 REQUIRED COMPONENTS Core Widgets Core5Compat Concurrent Network Svg Pdf PdfWidgets Multimedia MultimediaWidgets LinguistTools OpenGL)

# Homebrew の libarchive は keg-only なので明示的にパスを通す。
# Apple Silicon は /opt/homebrew、Intel Mac は /usr/local が Homebrew prefix。
# Universal Binary をビルドするとき、CI 上の Intel ランナーでは /usr/local の
# 方にライブラリが入るので両方検索する。
#
# CI は版を固定してソースからビルドした libarchive を LibArchive_ROOT で渡す
# (ci/build-libarchive.sh)。そのときは Homebrew 版を探索パスに足さない。
if(APPLE AND NOT LibArchive_ROOT AND NOT DEFINED ENV{LibArchive_ROOT})
  if(EXISTS /opt/homebrew/opt/libarchive)
    list(APPEND CMAKE_PREFIX_PATH /opt/homebrew/opt/libarchive)
  elseif(EXISTS /usr/local/opt/libarchive)
    list(APPEND CMAKE_PREFIX_PATH /usr/local/opt/libarchive)
  endif()
endif()
find_package(LibArchive REQUIRED)
# CI では同梱する libarchive の版を固定している。意図しない版 (ランナーに
# 元から入っているものなど) を拾ったら、ビルド前に止める。
set(FARMAN_REQUIRED_LIBARCHIVE_VERSION "" CACHE STRING
  "Fail the configure unless libarchive is exactly this version (empty: any)")
if(FARMAN_REQUIRED_LIBARCHIVE_VERSION)
  if(NOT LibArchive_VERSION VERSION_EQUAL FARMAN_REQUIRED_LIBARCHIVE_VERSION)
    message(FATAL_ERROR
      "libarchive ${FARMAN_REQUIRED_LIBARCHIVE_VERSION} is required, but found "
      "${LibArchive_VERSION} (${LibArchive_INCLUDE_DIRS})")
  endif()
endif()
message(STATUS "libarchive ${LibArchive_VERSION}: ${LibArchive_LIBRARIES}")

# uchardet (Mozilla Universal Charset Detector) — テキストビュアーの
# エンコード自動判定に使う。Homebrew では keg ではないので pkg-config 経由か
# 直接パスを通して見つける。
find_package(PkgConfig QUIET)
if(PkgConfig_FOUND)
  pkg_check_modules(UCHARDET QUIET IMPORTED_TARGET uchardet)
endif()
if(NOT UCHARDET_FOUND)
  # uchardet.h は通常 .../include/uchardet/uchardet.h に置かれる。
  # PATH_SUFFIXES uchardet で「uchardet/ サブディレクトリ内の uchardet.h」を
  # 探し、結果のパス (`.../include/uchardet`) をそのまま include に通す。
  # /opt/homebrew (Apple Silicon) と /usr/local (Intel) の両方を検索。
  find_path(UCHARDET_INCLUDE_DIR uchardet.h
    PATHS /opt/homebrew/include /usr/local/include /usr/include
    PATH_SUFFIXES uchardet)
  find_library(UCHARDET_LIBRARY uchardet
    PATHS /opt/homebrew/lib /usr/local/lib /usr/lib)
  if(NOT UCHARDET_INCLUDE_DIR OR NOT UCHARDET_LIBRARY)
    message(FATAL_ERROR "uchardet not found. Install via 'brew install uchardet' (macOS) or 'apt install libuchardet-dev' (Linux).")
  endif()
endif()

# libheif — HEIF/HEIC デコード用 (任意)。見つかったプラットフォームでのみ、
# QImageReader 用の HEIF プラグインを本体へ静的リンクする。macOS は Qt 同梱の
# qmacheif (Apple ImageIO) が HEIC を読むため、本番ビルドでは libheif を入れず
# このプラグインはビルドしない (ローカル開発で brew install libheif すると
# 有効化されコンパイル検証できる)。vcpkg は CONFIG パッケージ、Homebrew /
# apt は pkg-config を提供する。
set(FARMAN_HEIF_TARGET "")
# 1) CMake CONFIG パッケージ (vcpkg はこれを提供)。ターゲット名はバージョンで
#    libheif::heif / heif の両方がありうるので両対応する。
find_package(libheif CONFIG QUIET)
if(libheif_FOUND)
  if(TARGET libheif::heif)
    set(FARMAN_HEIF_TARGET libheif::heif)
  elseif(TARGET heif)
    set(FARMAN_HEIF_TARGET heif)
  endif()
endif()
# 2) pkg-config (Homebrew / apt が提供)。
if(NOT FARMAN_HEIF_TARGET AND PkgConfig_FOUND)
  pkg_check_modules(LIBHEIF QUIET IMPORTED_TARGET libheif)
  if(LIBHEIF_FOUND)
    set(FARMAN_HEIF_TARGET PkgConfig::LIBHEIF)
  endif()
endif()
# 3) 最後の手段: ヘッダ + ライブラリを直接探して imported target を作る
#    (Windows で pkg-config が無く、CONFIG のターゲット名も一致しない場合の保険)。
if(NOT FARMAN_HEIF_TARGET)
  find_path(HEIF_INCLUDE_DIR libheif/heif.h)
  find_library(HEIF_LIBRARY NAMES heif libheif)
  if(HEIF_INCLUDE_DIR AND HEIF_LIBRARY)
    add_library(Farman::heif UNKNOWN IMPORTED)
    set_target_properties(Farman::heif PROPERTIES
      IMPORTED_LOCATION "${HEIF_LIBRARY}"
      INTERFACE_INCLUDE_DIRECTORIES "${HEIF_INCLUDE_DIR}")
    set(FARMAN_HEIF_TARGET Farman::heif)
  endif()
endif()

# macOS .app バンドルに同梱するアイコン。
# - tools/generate_icon_assets.sh で images/icon.svg から手動で再生成する
#   (CMake からは自動実行しない)。
# - MACOSX_PACKAGE_LOCATION で Contents/Resources/ 配下に配置され、
#   下の MACOSX_BUNDLE_ICON_FILE が Info.plist の CFBundleIconFile を埋める。
set(FARMAN_MACOS_ICON "${CMAKE_SOURCE_DIR}/images/icon.icns")
if(APPLE AND EXISTS "${FARMAN_MACOS_ICON}")
  set_source_files_properties("${FARMAN_MACOS_ICON}" PROPERTIES
    MACOSX_PACKAGE_LOCATION "Resources")
endif()

qt_add_executable(farman
  src/main.cpp
  resources/farman.qrc
  src/ui/MainWindow.cpp
  src/ui/FileListPane.cpp
  src/ui/FileListView.cpp
  src/ui/DragPixmap.cpp
  src/ui/FileListThumbnailView.cpp
  src/ui/FileListDelegate.cpp
  src/ui/FileListThumbnailDelegate.cpp
  src/ui/FileManagerPanel.cpp
  src/ui/PreviewPane.cpp
  src/ui/PreviewController.cpp
  src/ui/ViewerPanel.cpp
  src/ui/LogPane.cpp
  src/ui/ProgressDialog.cpp
  src/ui/SettingsDialog.cpp
  src/ui/ShortcutListDialog.cpp
  src/ui/ViewerTab.cpp
  src/ui/PluginsTab.cpp
  src/ui/ArchiveTab.cpp
  src/ui/UpdateAvailableDialog.cpp
  src/ui/WhatsNewDialog.cpp
  src/ui/TipsDialog.cpp
  src/ui/KeybindingTab.cpp
  src/ui/AppearanceTab.cpp
  src/ui/BehaviorTab.cpp
  src/ui/GeneralTab.cpp
  src/ui/ExternalAppsTab.cpp
  src/ui/SortFilterDialog.cpp
  src/ui/TransferConfirmDialog.cpp
  src/ui/OverwriteDialog.cpp
  src/ui/DeleteConfirmDialog.cpp
  src/ui/BulkRenameDialog.cpp
  src/ui/BookmarkListDialog.cpp
  src/ui/BookmarkEditDialog.cpp
  src/ui/HistoryDialog.cpp
  src/ui/SearchDialog.cpp
  src/ui/PropertiesDialog.cpp
  src/ui/CreateArchiveDialog.cpp
  src/ui/ExtractArchiveDialog.cpp
  src/ui/DirectoryCompareDialog.cpp
  src/ui/ClickableLabel.cpp
  src/core/FileItem.cpp
  src/core/BookmarkManager.cpp
  src/core/DirectoryHistory.cpp
  src/core/Logger.cpp
  src/core/UserCommand.cpp
  src/core/PlaceholderExpander.cpp
  src/core/UserCommandRunner.cpp
  src/core/UserCommandManager.cpp
  src/core/AppPresets.cpp
  src/core/ArchiveContext.cpp
  src/core/ArchiveDispatcher.cpp
  src/core/ArchiveFormatCatalog.cpp
  src/core/IArchivePlugin.cpp
  src/core/ArchiveEntryName.cpp
  src/core/NestedArchive.cpp
  src/core/ThumbnailCache.cpp
  src/core/ThumbnailWorker.cpp
  src/core/DirectorySizeCache.cpp
  src/core/PathLock.cpp
  src/core/DirectorySizeWorker.cpp
  src/core/UpdateChecker.cpp
  src/core/UpdateDownloader.cpp
  src/core/PluginInstaller.cpp
  src/core/PluginCatalog.cpp
  src/core/PluginDownloader.cpp
  src/utils/Dialogs.cpp
  src/utils/FarmanMessageBox.cpp
  src/utils/EnterClickFilter.cpp
  src/utils/CancellableLoadPage.cpp
  src/utils/ArchivePath.cpp
  src/utils/FsLink.cpp
  src/utils/Quarantine.cpp
  src/utils/SafeLinks.cpp
  src/utils/RestartSupport.cpp
  src/utils/MediaMatchers.cpp
  src/utils/MarkdownSanitize.cpp
  src/utils/ExifReader.cpp
  src/core/workers/WorkerBase.cpp
  src/core/workers/CopyWorker.cpp
  src/core/workers/MoveWorker.cpp
  src/core/workers/RemoveWorker.cpp
  src/core/workers/SearchWorker.cpp
  src/core/workers/PropertiesWorker.cpp
  src/core/workers/ArchiveCreateWorker.cpp
  src/core/workers/ArchiveExtractWorker.cpp
  src/core/workers/ArchiveExtractEntriesWorker.cpp
  src/core/workers/DirectoryCompareWorker.cpp
  src/model/FileListModel.cpp
  src/viewer/IViewerPlugin.cpp
  src/viewer/ViewerThemeFields.cpp
  src/viewer/ViewerDispatcher.cpp
  src/viewer/TextView.cpp
  src/viewer/MarkdownView.cpp
  src/viewer/MarkdownViewerWindow.cpp
  src/viewer/TextViewerWindow.cpp
  src/viewer/ImageView.cpp
  src/viewer/ImageViewerWindow.cpp
  src/viewer/BinaryView.cpp
  src/viewer/BinaryViewerWindow.cpp
  src/viewer/PdfView.cpp
  src/viewer/PdfViewerWindow.cpp
  src/viewer/CsvView.cpp
  src/viewer/CsvViewerWindow.cpp
  src/viewer/PsdReader.cpp
  src/viewer/AiReader.cpp
  src/keybinding/ICommand.cpp
  src/keybinding/CommandRegistry.cpp
  src/keybinding/CommandLayout.cpp
  src/keybinding/KeyBindingManager.cpp
  src/keybinding/ViewerCommands.cpp
  src/keybinding/ViewerKeyBindingManager.cpp
  src/viewer/ViewerShortcutMap.cpp
  src/viewer/ViewerHints.cpp
  src/keybinding/commands/BaseCommand.cpp
  src/keybinding/commands/NavigationCommands.cpp
  src/keybinding/commands/SelectionCommands.cpp
  src/keybinding/commands/PaneCommands.cpp
  src/keybinding/commands/FileOperationCommands.cpp
  src/keybinding/commands/ApplicationCommands.cpp
  src/settings/Settings.cpp
  src/settings/ColorScheme.cpp
  src/settings/PresetIO.cpp
)

# macOS の場合のみ .icns をバンドルに同梱
if(APPLE AND EXISTS "${FARMAN_MACOS_ICON}")
  target_sources(farman PRIVATE "${FARMAN_MACOS_ICON}")
endif()

# Windows の場合は .rc 経由で farman.exe にアイコンリソースを埋め込む。
# これが無いと Windows Explorer / タスクバー / Add/Remove Programs のすべてで
# 既定の Windows EXE アイコン (灰色) が表示されてしまう (Qt の
# QApplication::setWindowIcon は実行時のウィンドウ装飾だけで、exe のリソースとは
# 別経路)。
if(WIN32)
  set(FARMAN_WINDOWS_ICON "${CMAKE_CURRENT_SOURCE_DIR}/images/icon.ico")
  if(EXISTS "${FARMAN_WINDOWS_ICON}")
    configure_file(
      "${CMAKE_CURRENT_SOURCE_DIR}/windows/farman.rc.in"
      "${CMAKE_CURRENT_BINARY_DIR}/farman.rc"
      @ONLY)
    target_sources(farman PRIVATE "${CMAKE_CURRENT_BINARY_DIR}/farman.rc")
  endif()
endif()

target_include_directories(farman PRIVATE
  ${CMAKE_SOURCE_DIR}/src
)

# FARMAN_VERSION: 実行ファイルに埋め込むバージョン文字列。
#   - 通常は project() の VERSION (x.y.z) をそのまま使う
#   - CI でテストタグ (`v0.9.1-test` 等) から作る test ビルドでは、
#     `-DFARMAN_VERSION_SUFFIX=test` を渡すと "0.9.1-test" になる。
#     semver の prerelease 規約 ("0.9.1-test < 0.9.1") に乗るので、
#     test ビルドから安定版へのアップデート検知が正しく働く。
set(FARMAN_VERSION_SUFFIX "" CACHE STRING
  "Optional prerelease suffix appended to FARMAN_VERSION (e.g. \"test\" → 0.9.1-test)")
if(FARMAN_VERSION_SUFFIX)
  set(FARMAN_VERSION_STRING "${PROJECT_VERSION}-${FARMAN_VERSION_SUFFIX}")
else()
  set(FARMAN_VERSION_STRING "${PROJECT_VERSION}")
endif()
message(STATUS "FARMAN_VERSION = ${FARMAN_VERSION_STRING}")

# ── ビルドリビジョン ───────────────────────────────────────────
# 同じバージョン文字列 (例 "1.0.0-test") のビルドを見分けるための識別子。
# test タグは打ち直す運用なので、版数だけでは手元のビルドが最新かどうかが
# 分からない。次の 3 つを組み合わせて About / ログ / 配布ファイル名に出す。
#
#   FARMAN_BUILD_NUMBER    CI の run number。単調増加なので新旧が一目で分かる
#   FARMAN_BUILD_COMMIT    短縮コミット ID。どのコードかを一意に特定できる
#   FARMAN_BUILD_TIMESTAMP ビルド日時。run number が無いローカルビルド用の保険
#
# **FARMAN_VERSION には混ぜない**。UpdateChecker のバージョン比較と、プラグインの
# MinHostVersion ゲート (hostSatisfiesMinVersion) がこの文字列を解析するため。
#
# いずれも「構成時」に決まる。CI は毎回クリーン構成するので実質ビルド時と同じ。
# ローカルで commit したあと再構成せずにビルドするとコミット ID が古いままに
# なるが、ローカルビルドの識別は日時側で足りるので許容する。
set(FARMAN_BUILD_NUMBER "" CACHE STRING
  "CI build number embedded in the binary (GitHub Actions github.run_number)")

string(TIMESTAMP FARMAN_BUILD_TIMESTAMP_STR "%Y-%m-%d %H:%M UTC" UTC)

set(FARMAN_BUILD_COMMIT_STR "")
find_program(FARMAN_GIT_EXECUTABLE git)
if(FARMAN_GIT_EXECUTABLE)
  execute_process(
    COMMAND ${FARMAN_GIT_EXECUTABLE} rev-parse --short=7 HEAD
    WORKING_DIRECTORY ${CMAKE_SOURCE_DIR}
    OUTPUT_VARIABLE FARMAN_BUILD_COMMIT_STR
    OUTPUT_STRIP_TRAILING_WHITESPACE
    ERROR_QUIET)
  if(FARMAN_BUILD_COMMIT_STR)
    # 追跡中のファイルに未コミットの変更があれば "+" を付ける。
    # 未追跡ファイル (ビルド生成物など) は無視する。
    execute_process(
      COMMAND ${FARMAN_GIT_EXECUTABLE} status --porcelain --untracked-files=no
      WORKING_DIRECTORY ${CMAKE_SOURCE_DIR}
      OUTPUT_VARIABLE FARMAN_GIT_DIRTY
      ERROR_QUIET)
    if(FARMAN_GIT_DIRTY)
      set(FARMAN_BUILD_COMMIT_STR "${FARMAN_BUILD_COMMIT_STR}+")
    endif()
  endif()
endif()

message(STATUS "FARMAN_BUILD_NUMBER    = ${FARMAN_BUILD_NUMBER}")
message(STATUS "FARMAN_BUILD_COMMIT    = ${FARMAN_BUILD_COMMIT_STR}")
message(STATUS "FARMAN_BUILD_TIMESTAMP = ${FARMAN_BUILD_TIMESTAMP_STR}")

target_compile_definitions(farman PRIVATE
  FARMAN_VERSION=${FARMAN_VERSION_STRING}
  FARMAN_BUILD_NUMBER="${FARMAN_BUILD_NUMBER}"
  FARMAN_BUILD_COMMIT="${FARMAN_BUILD_COMMIT_STR}"
  FARMAN_BUILD_TIMESTAMP="${FARMAN_BUILD_TIMESTAMP_STR}"
)

# GUI アプリとしてビルド:
#   macOS  → .app バンドル (build/farman.app)
#   Windows → ウィンドウ無しの GUI exe (黒い cmd ウィンドウが付かない)
#   Linux   → 何もしない (通常の ELF 実行ファイル)
# 開発時にデバッグログを Terminal で見たい場合は、バンドル内の素の実行
# ファイルを直接叩けばよい:
#   ./build/farman.app/Contents/MacOS/farman
set_target_properties(farman PROPERTIES
  MACOSX_BUNDLE                          TRUE
  WIN32_EXECUTABLE                       TRUE
  MACOSX_BUNDLE_BUNDLE_NAME              "farman"
  MACOSX_BUNDLE_GUI_IDENTIFIER           "co.jp.mashsoft.farman"
  MACOSX_BUNDLE_BUNDLE_VERSION           "${PROJECT_VERSION}"
  MACOSX_BUNDLE_SHORT_VERSION_STRING     "${PROJECT_VERSION}"
  MACOSX_BUNDLE_COPYRIGHT                "Copyright (c) Mashsoft Inc."
  MACOSX_BUNDLE_ICON_FILE                "icon.icns"
)

# 翻訳: .ts → .qm を生成し、Qt リソースとして実行ファイルに埋め込む。
# `cmake --build build --target update_translations` で .ts を更新できる
# (Qt 6.10+ が `update_translations` という集約ターゲットを自動生成するため
# LUPDATE_TARGET は明示しない。明示すると Qt の自動生成と衝突する)。
qt_add_translations(farman
  TS_FILES translations/farman_ja.ts
  RESOURCE_PREFIX /translations
)

target_link_libraries(farman PRIVATE
  Qt6::Core
  Qt6::Widgets
  Qt6::Core5Compat
  Qt6::Concurrent
  Qt6::Network
  Qt6::Svg
  Qt6::Pdf
  Qt6::PdfWidgets
  LibArchive::LibArchive
)
# Qt6::OpenGL は farman 本体では直接使わないが、外部 3D ビュアープラグイン
# (farman-plugin-3d) がロード時に libQt6OpenGL を必要とする。本体にリンクして
# おくことで、macdeployqt / windeployqt / linuxdeployqt が配布物へ同梱し、
# 別ディレクトリに置かれたプラグインからも解決できるようにする。
# (assimp は本体では使わないため、プラグイン側で静的リンクして自己完結させる。)
#
# Linux では farman が Qt6OpenGL のシンボルを実際には参照しないため、通常リンク
# だとリンカの --as-needed で DT_NEEDED から落ちてしまう。すると (1) linuxdeployqt
# の依存スキャンに乗らず同梱されない、(2) 同梱しても farman 起動時にロードされない
# ため、外部プラグインを dlopen したときにプロセス未ロード & RUNPATH 非伝播で
# libQt6OpenGL.so.6 が解決できず "cannot open shared object file" で失敗する。
# --no-as-needed で NEEDED を強制保持し、起動時に必ずロードさせる (プロセスに
# 載れば dlopen したプラグインからも soname 一致で解決される)。
# macOS はフレームワーク @rpath 解決で問題なく、Windows は明示 DLL コピー
# (release.yml) で対応するため、この処置は Linux 限定。
if(UNIX AND NOT APPLE)
  target_link_libraries(farman PRIVATE
    -Wl,--no-as-needed Qt6::OpenGL -Wl,--as-needed)
else()
  target_link_libraries(farman PRIVATE Qt6::OpenGL)
endif()

# HEIF/HEIC 画像プラグイン (libheif が見つかったときのみ)。静的 Qt プラグイン
# として本体へリンクし、Q_IMPORT_PLUGIN で取り込む (main.cpp 側、
# FARMAN_HAVE_HEIF で分岐)。QImageReader のレジストリはプロセス共通なので、
# 動的ロードされる画像ビュアープラグインからも HEIC が読めるようになる。
if(FARMAN_HEIF_TARGET)
  add_library(FarmanHeifPlugin STATIC src/imageio/HeifImagePlugin.cpp)
  set_target_properties(FarmanHeifPlugin PROPERTIES AUTOMOC ON)
  target_compile_definitions(FarmanHeifPlugin PRIVATE QT_STATICPLUGIN)
  target_link_libraries(FarmanHeifPlugin PRIVATE Qt6::Gui ${FARMAN_HEIF_TARGET})
  target_link_libraries(farman PRIVATE FarmanHeifPlugin)
  target_compile_definitions(farman PRIVATE FARMAN_HAVE_HEIF)
  message(STATUS "farman: HEIF/HEIC image plugin enabled (${FARMAN_HEIF_TARGET})")
else()
  message(STATUS "farman: libheif not found; HEIF/HEIC plugin disabled (macOS uses qmacheif)")
endif()

set(FARMAN_PLUGIN_COMMON_SOURCES
  src/viewer/IViewerPlugin.cpp
  src/viewer/ViewerThemeFields.cpp
  src/settings/Settings.cpp
  src/settings/ColorScheme.cpp
  src/core/UserCommand.cpp
  src/core/Logger.cpp
  src/utils/CancellableLoadPage.cpp
  src/utils/EnterClickFilter.cpp
  # setMarkdown に渡す前の raw HTML 無害化。Markdown ビュアープラグインが使う。
  src/utils/MarkdownSanitize.cpp
  src/utils/SafeLinks.cpp
  # 対象ファイルパターンの照合。IViewerPlugin::canHandle() が使う。
  src/utils/MediaMatchers.cpp
  # ショートカットのコマンドカタログ（プラグインの取得 API 実装で使う）と、
  # 本体から push された割当を保持するローカルホルダ（ビュアーのディスパッチで使う）。
  src/keybinding/ViewerCommands.cpp
  src/viewer/ViewerShortcutMap.cpp
  src/viewer/ViewerHints.cpp
)

function(add_farman_official_viewer_plugin target plugin_dir)
  qt_add_plugin(${target}
    CLASS_NAME ${target}
    ${ARGN}
  )
  set_target_properties(${target} PROPERTIES
    PREFIX ""
    LIBRARY_OUTPUT_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}/plugins/viewers"
    RUNTIME_OUTPUT_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}/plugins/viewers"
  )
  if(WIN32)
    set_target_properties(${target} PROPERTIES
      LIBRARY_OUTPUT_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}/$<CONFIG>/plugins/viewers"
      RUNTIME_OUTPUT_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}/$<CONFIG>/plugins/viewers"
    )
  elseif(APPLE)
    set_target_properties(${target} PROPERTIES
      LIBRARY_OUTPUT_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}/farman.app/Contents/PlugIns/viewers"
    )
  endif()
  target_include_directories(${target} PRIVATE
    ${CMAKE_SOURCE_DIR}/src
    ${CMAKE_SOURCE_DIR}/${plugin_dir}
  )
  target_compile_definitions(${target} PRIVATE
    FARMAN_VERSION=${FARMAN_VERSION_STRING}
  )
  target_link_libraries(${target} PRIVATE
    Qt6::Core
    Qt6::Widgets
    Qt6::Core5Compat
    Qt6::Concurrent
    Qt6::Network
    Qt6::Svg
    Qt6::Pdf
    Qt6::PdfWidgets
    LibArchive::LibArchive
  )
  if(TARGET PkgConfig::UCHARDET)
    target_link_libraries(${target} PRIVATE PkgConfig::UCHARDET)
  else()
    target_include_directories(${target} PRIVATE ${UCHARDET_INCLUDE_DIR})
    target_link_libraries(${target} PRIVATE ${UCHARDET_LIBRARY})
  endif()
endfunction()

add_farman_official_viewer_plugin(TextViewerPlugin plugins/official/text-viewer
  plugins/official/text-viewer/TextViewerPlugin.cpp
  plugins/official/text-viewer/TextViewerSettingsPage.cpp
  src/viewer/TextView.cpp
  src/viewer/TextViewerWindow.cpp
  ${FARMAN_PLUGIN_COMMON_SOURCES}
)

add_farman_official_viewer_plugin(MarkdownViewerPlugin plugins/official/markdown-viewer
  plugins/official/markdown-viewer/MarkdownViewerPlugin.cpp
  plugins/official/markdown-viewer/MarkdownViewerSettingsPage.cpp
  src/viewer/MarkdownView.cpp
  src/viewer/MarkdownViewerWindow.cpp
  ${FARMAN_PLUGIN_COMMON_SOURCES}
)

add_farman_official_viewer_plugin(ImageViewerPlugin plugins/official/image-viewer
  plugins/official/image-viewer/ImageViewerPlugin.cpp
  plugins/official/image-viewer/ImageViewerSettingsPage.cpp
  src/viewer/ImageView.cpp
  src/viewer/ImageViewerWindow.cpp
  src/viewer/PsdReader.cpp
  src/viewer/AiReader.cpp
  src/utils/ExifReader.cpp
  ${FARMAN_PLUGIN_COMMON_SOURCES}
)

add_farman_official_viewer_plugin(PdfViewerPlugin plugins/official/pdf-viewer
  plugins/official/pdf-viewer/PdfViewerPlugin.cpp
  plugins/official/pdf-viewer/PdfViewerSettingsPage.cpp
  src/viewer/PdfView.cpp
  src/viewer/PdfViewerWindow.cpp
  ${FARMAN_PLUGIN_COMMON_SOURCES}
)

add_farman_official_viewer_plugin(CsvViewerPlugin plugins/official/csv-viewer
  plugins/official/csv-viewer/CsvViewerPlugin.cpp
  plugins/official/csv-viewer/CsvViewerSettingsPage.cpp
  src/viewer/CsvView.cpp
  src/viewer/CsvViewerWindow.cpp
  ${FARMAN_PLUGIN_COMMON_SOURCES}
)

add_farman_official_viewer_plugin(BinaryViewerPlugin plugins/official/binary-viewer
  plugins/official/binary-viewer/BinaryViewerPlugin.cpp
  plugins/official/binary-viewer/BinaryViewerSettingsPage.cpp
  src/viewer/BinaryView.cpp
  src/viewer/BinaryViewerWindow.cpp
  ${FARMAN_PLUGIN_COMMON_SOURCES}
)

add_farman_official_viewer_plugin(MediaViewerPlugin plugins/official/media-viewer
  plugins/official/media-viewer/MediaViewerPlugin.cpp
  plugins/official/media-viewer/MediaViewerSettingsPage.cpp
  src/viewer/MediaView.cpp
  src/viewer/MediaViewerWindow.cpp
  ${FARMAN_PLUGIN_COMMON_SOURCES}
)
# Qt Multimedia はこのプラグインだけが使う (farman 本体にはリンクしない)。
target_link_libraries(MediaViewerPlugin PRIVATE
  Qt6::Multimedia
  Qt6::MultimediaWidgets
)

# ── アーカイブ (非ビュアー) 外部プラグインについて ─────────────────
# farman 本体は IArchivePlugin (src/core/IArchivePlugin.h) を「ABI」として公開し、
# 起動時に外部プラグインディレクトリ <AppData>/plugins/archives/ から動的ロードする
# (ArchiveDispatcher)。アーカイブプラグイン自体は本体に同梱せず、別リポジトリで
# 配布・ビルドする。
#   - LZH (lha) プラグイン: farman-plugin-lzh リポジトリ
# 本体側はホスト基盤 (ArchiveDispatcher / ArchiveContext 委譲 / ArchivePath 登録) と
# ABI ヘッダのみを持つ。

add_dependencies(farman
  TextViewerPlugin
  MarkdownViewerPlugin
  ImageViewerPlugin
  PdfViewerPlugin
  CsvViewerPlugin
  BinaryViewerPlugin
  MediaViewerPlugin
)

# uchardet をリンク (pkg-config が見つけたら IMPORTED ターゲット、
# そうでなければ直接 find_library で得たパスを使う)
if(TARGET PkgConfig::UCHARDET)
  target_link_libraries(farman PRIVATE PkgConfig::UCHARDET)
else()
  target_include_directories(farman PRIVATE ${UCHARDET_INCLUDE_DIR})
  target_link_libraries(farman PRIVATE ${UCHARDET_LIBRARY})
endif()

# Test executable for Worker functionality
qt_add_executable(test_worker
  src/test_worker.cpp
  src/core/workers/WorkerBase.cpp
  src/core/workers/CopyWorker.cpp
  src/core/workers/MoveWorker.cpp
  src/utils/FsLink.cpp
  src/ui/ProgressDialog.cpp
  src/utils/Dialogs.cpp
  src/utils/FarmanMessageBox.cpp
  # ProgressDialog が Settings に依存するので test_worker でも Settings を含める。
  # Settings.cpp は core/UserCommand.h を include しており、defaults / JSON の
  # 各シンボルが未定義になるので UserCommand.cpp も同梱する (Manager / Runner は
  # Settings 自体は使わないので不要)。
  src/settings/Settings.cpp
  src/settings/ColorScheme.cpp
  src/core/BookmarkManager.cpp
  src/core/UserCommand.cpp
)

target_include_directories(test_worker PRIVATE
  ${CMAKE_SOURCE_DIR}/src
)

target_link_libraries(test_worker PRIVATE
  Qt6::Core
  Qt6::Widgets
)

# 自動テスト。配布ビルドには不要なので、必要なときだけ有効にする:
#   cmake -B build-tests -DFARMAN_BUILD_TESTS=ON ... && cmake --build build-tests
#   ctest --test-dir build-tests
option(FARMAN_BUILD_TESTS "Build automated tests" OFF)
if(FARMAN_BUILD_TESTS)
  find_package(Qt6 REQUIRED COMPONENTS Test CorePrivate)
  enable_testing()
  qt_add_executable(tst_safetextbrowser
    tests/tst_safetextbrowser.cpp
    src/viewer/MarkdownView.cpp
    src/ui/WhatsNewDialog.cpp
    src/ui/UpdateAvailableDialog.cpp
    ${FARMAN_PLUGIN_COMMON_SOURCES}
  )
  target_include_directories(tst_safetextbrowser PRIVATE ${CMAKE_SOURCE_DIR}/src)
  target_compile_definitions(tst_safetextbrowser PRIVATE FARMAN_VERSION=${FARMAN_VERSION_STRING})
  target_link_libraries(tst_safetextbrowser PRIVATE
    Qt6::Core Qt6::CorePrivate Qt6::Widgets Qt6::Core5Compat Qt6::Concurrent Qt6::Network Qt6::Test)
  if(TARGET PkgConfig::UCHARDET)
    target_link_libraries(tst_safetextbrowser PRIVATE PkgConfig::UCHARDET)
  else()
    target_include_directories(tst_safetextbrowser PRIVATE ${UCHARDET_INCLUDE_DIR})
    target_link_libraries(tst_safetextbrowser PRIVATE ${UCHARDET_LIBRARY})
  endif()
  add_test(NAME safetextbrowser COMMAND tst_safetextbrowser)
  set_tests_properties(safetextbrowser PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")
endif()

# 3D モデルビュアーは外部プラグイン farman-plugin-3d として提供する (描画本体・
# Assimp 依存はすべてプラグイン側)。本体は Assimp に依存しないが、プラグインが
# ロード時に libQt6OpenGL を必要とするため、本体は Qt6::OpenGL をリンクして
# 配布物へ同梱する (上の target_link_libraries(farman ...))。
