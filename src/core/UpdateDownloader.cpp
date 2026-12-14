#include "UpdateDownloader.h"

#include "Logger.h"
#include "UpdateChecker.h"

#include <QCryptographicHash>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QProcess>
#include <QRegularExpression>
#include <QStandardPaths>
#include <QSysInfo>
#include <QCoreApplication>
#include <QTemporaryDir>

namespace Farman {

namespace {

constexpr const char* kUserAgent = "farman-updater";

// 本体ファイルを置く一時ディレクトリ。
QString updateCacheDir() {
  const QString base =
    QStandardPaths::writableLocation(QStandardPaths::CacheLocation);
  return QDir(base).filePath(QStringLiteral("updates"));
}

// アーキテクチャ判定 (assets 名のマッチに使う)。
QString currentArchKey() {
  const QString a = QSysInfo::currentCpuArchitecture();
  if (a == QLatin1String("arm64")) return QStringLiteral("arm64");
  if (a == QLatin1String("x86_64")) return QStringLiteral("x86_64");
  return a;
}

// SHA-256 の 16 進表記 (小文字 64 桁) か。
bool isSha256Hex(const QString& s) {
  static const QRegularExpression re(QStringLiteral("^[0-9a-f]{64}$"));
  return re.match(s).hasMatch();
}

#if defined(Q_OS_MACOS)
// 外部コマンドを同期実行する。終了コード 0 で true。出力は stdout + stderr。
bool runTool(const QString& program, const QStringList& args,
             QString* output = nullptr, int timeoutMs = 120000) {
  QProcess p;
  p.setProcessChannelMode(QProcess::MergedChannels);
  p.start(program, args);
  if (!p.waitForStarted(10000)) return false;
  if (!p.waitForFinished(timeoutMs)) {
    p.kill();
    p.waitForFinished(5000);
    return false;
  }
  if (output) *output = QString::fromUtf8(p.readAll());
  return p.exitStatus() == QProcess::NormalExit && p.exitCode() == 0;
}

// codesign -dv の出力から TeamIdentifier を取り出す。無ければ空。
QString codeSignTeamId(const QString& bundlePath) {
  QString out;
  if (!runTool(QStringLiteral("/usr/bin/codesign"),
               { QStringLiteral("-dv"), QStringLiteral("--verbose=2"), bundlePath },
               &out, 30000)) {
    return QString();
  }
  // Apple の Team ID は英大文字と数字の 10 桁。それ以外 ("not set" など) は空。
  static const QRegularExpression re(QStringLiteral("^TeamIdentifier=([A-Z0-9]{10})$"),
                                     QRegularExpression::MultilineOption);
  return re.match(out).captured(1);
}

// Apple が発行した Developer ID Application 証明書で、Team ID が team のものだけを
// 通す codesign の requirement。TeamIdentifier の表示は自己署名の証明書でも
// subject の OU から作れるので、文字列の比較だけでは足りない。
//   1.2.840.113635.100.6.2.6  : Developer ID 中間 CA
//   1.2.840.113635.100.6.1.13 : Developer ID Application の葉証明書
QString developerIdRequirement(const QString& team) {
  return QStringLiteral(
    "=anchor apple generic and certificate 1[field.1.2.840.113635.100.6.2.6] exists "
    "and certificate leaf[field.1.2.840.113635.100.6.1.13] exists "
    "and certificate leaf[subject.OU] = \"%1\"").arg(team);
}

// 実行中の farman.app のパス (…/farman.app)。バンドル外なら空。
QString runningAppBundlePath() {
  QDir dir(QCoreApplication::applicationDirPath());  // …/Contents/MacOS
  if (dir.dirName() != QLatin1String("MacOS")) return QString();
  if (!dir.cdUp() || !dir.cdUp()) return QString();
  return dir.absolutePath();
}

// ダウンロードした DMG の中の farman.app が、実行中の farman と同じ
// Developer ID (Team ID = expectedTeam) で正しく署名されているかを確かめる。
// 問題なければ空文字、あればその理由を返す。
QString verifyMacDmgSignature(const QString& dmgPath, const QString& workDir,
                              const QString& expectedTeam, const QString& expectedVersion) {
  if (expectedTeam.isEmpty()) {
    return QStringLiteral(
      "This farman is not signed with a Developer ID, so the update's signature "
      "cannot be checked. Please download the update manually.");
  }

  QTemporaryDir mountDir(QDir(workDir).filePath(QStringLiteral("mnt-XXXXXX")));
  if (!mountDir.isValid()) {
    return QStringLiteral("Could not create a mount point to verify the update");
  }
  QString out;
  if (!runTool(QStringLiteral("/usr/bin/hdiutil"),
               { QStringLiteral("attach"), QStringLiteral("-nobrowse"),
                 QStringLiteral("-noautoopen"), QStringLiteral("-readonly"),
                 QStringLiteral("-mountpoint"), mountDir.path(), dmgPath },
               &out)) {
    return QStringLiteral("Could not mount the downloaded disk image: %1")
             .arg(out.trimmed());
  }

  QString reason;
  const QString app = QDir(mountDir.path()).filePath(QStringLiteral("farman.app"));
  if (!runTool(QStringLiteral("/usr/bin/codesign"),
               { QStringLiteral("--verify"), QStringLiteral("--deep"),
                 QStringLiteral("--strict"), QStringLiteral("-R"),
                 developerIdRequirement(expectedTeam), app },
               &out)) {
    reason = QStringLiteral("The update is not signed with farman's Developer ID: %1")
               .arg(out.trimmed());
  } else {
    // 正規に署名された古い版 (直した脆弱性を含む) への差し戻しを防ぐため、
    // 中身の版がリリースの版と同じで、今の版より新しいことも確かめる。
    QString ver;
    runTool(QStringLiteral("/usr/libexec/PlistBuddy"),
            { QStringLiteral("-c"), QStringLiteral("Print :CFBundleShortVersionString"),
              QDir(app).filePath(QStringLiteral("Contents/Info.plist")) },
            &ver, 10000);
    ver = ver.trimmed();
    const QString current = QCoreApplication::applicationVersion();
    if (ver.isEmpty() || UpdateChecker::compareVersions(ver, expectedVersion) != 0) {
      reason = QStringLiteral("The update's version (%1) does not match the release (%2)")
                 .arg(ver.isEmpty() ? QStringLiteral("unknown") : ver, expectedVersion);
    } else if (!current.isEmpty() && UpdateChecker::compareVersions(ver, current) <= 0) {
      reason = QStringLiteral("The update (%1) is not newer than this farman (%2)")
                 .arg(ver, current);
    }
  }

  if (!runTool(QStringLiteral("/usr/bin/hdiutil"),
               { QStringLiteral("detach"), mountDir.path(), QStringLiteral("-quiet") })) {
    runTool(QStringLiteral("/usr/bin/hdiutil"),
            { QStringLiteral("detach"), mountDir.path(), QStringLiteral("-force"),
              QStringLiteral("-quiet") });
  }
  return reason;
}
#endif

} // anonymous namespace

UpdateDownloader::UpdateDownloader(QObject* parent) : QObject(parent) {
  m_nam = new QNetworkAccessManager(this);
}

UpdateDownloader::~UpdateDownloader() = default;

QString UpdateDownloader::assetPatternForThisPlatform() {
#if defined(Q_OS_MACOS)
  // 現状の release.yml は macOS = arm64 限定で DMG を出している。
  return QStringLiteral("macos-%1.dmg").arg(currentArchKey());
#elif defined(Q_OS_WIN)
  // Windows は Inno Setup の setup.exe。
  // release.yml は Microsoft の慣例に従って x86_64 ではなく `x64` 短縮表記で
  // アセット名を作っているので、currentArchKey() ("x86_64") をそのまま使うと
  // ミスマッチする。Windows x64 を明示的にハードコードする。
  // (将来 Windows on ARM64 をサポートする場合は arch 別に分岐させる)
  return QStringLiteral("windows-x64-setup.exe");
#elif defined(Q_OS_LINUX)
  // Linux は AppImage (.deb もあるが、自動更新では AppImage を優先)
  return QStringLiteral("linux-%1.AppImage").arg(currentArchKey());
#else
  return QString();
#endif
}

void UpdateDownloader::start(const ReleaseInfo& release) {
  if (m_state != State::Idle) return;

  // アセット選択: assets[] の中で、現プラットフォーム用パターンを末尾に含む
  // ものを 1 件選ぶ。複数候補があれば最初の 1 件。
  const QString pattern = assetPatternForThisPlatform();
  if (pattern.isEmpty()) {
    emit finished(false,
      QStringLiteral("Unsupported platform for auto-update"));
    return;
  }
  m_asset = {};
  m_sha256Asset = {};
  m_releaseVersion = release.version;
  for (const ReleaseAsset& a : release.assets) {
    if (a.name.endsWith(pattern, Qt::CaseInsensitive)) {
      m_asset = a;
      break;
    }
  }
  if (m_asset.name.isEmpty()) {
    emit finished(false,
      QStringLiteral("No matching asset found for %1").arg(pattern));
    return;
  }
  // アセット名はそのまま保存先のファイル名に使うので、パス区切りなどを含む
  // ものは受け付けない。
  if (m_asset.name != QFileInfo(m_asset.name).fileName()
      || m_asset.name.contains(QLatin1Char('\\'))
      || m_asset.name.startsWith(QLatin1Char('.'))) {
    emit finished(false,
      QStringLiteral("Unexpected asset name: %1").arg(m_asset.name));
    return;
  }
  // 対応する .sha256 (必須。無いリリースは検証できないので更新しない)
  const QString sha256Name = m_asset.name + QStringLiteral(".sha256");
  for (const ReleaseAsset& a : release.assets) {
    if (a.name == sha256Name) {
      m_sha256Asset = a;
      break;
    }
  }

  // 保存先を準備
  QDir().mkpath(updateCacheDir());
  m_savePath        = QDir(updateCacheDir()).filePath(m_asset.name);
  m_downloadTmpPath = m_savePath + QStringLiteral(".part");
  m_receivedBytes = 0;
  m_totalBytes    = m_asset.sizeBytes;

  if (m_sha256Asset.downloadUrl.isEmpty()) {
    // 以前は検証をスキップしてそのまま入れていたが、改ざんされた本体を
    // 検知できないので、.sha256 の無いリリースは自動更新しない。
    emit finished(false,
      QStringLiteral("No checksum (%1) in the release; cannot verify the update")
        .arg(sha256Name));
    return;
  }
  fetchSha256();
}

void UpdateDownloader::fetchSha256() {
  m_state = State::FetchingSha256;
  emit phaseChanged(tr("Fetching checksum..."));
  QNetworkRequest req{QUrl(m_sha256Asset.downloadUrl)};
  req.setHeader(QNetworkRequest::UserAgentHeader, QString::fromLatin1(kUserAgent));
  req.setAttribute(QNetworkRequest::RedirectPolicyAttribute,
                   QNetworkRequest::NoLessSafeRedirectPolicy);
  req.setTransferTimeout(15000);
  m_reply = m_nam->get(req);
  connect(m_reply, &QNetworkReply::finished, this,
          &UpdateDownloader::onSha256Finished);
}

void UpdateDownloader::onSha256Finished() {
  if (!m_reply) return;
  QNetworkReply* reply = m_reply;
  m_reply = nullptr;
  reply->deleteLater();
  if (reply->error() != QNetworkReply::NoError) {
    // 取得できなければ検証できないので中止する (以前は検証を飛ばしていた)。
    m_state = State::Idle;
    emit finished(false,
      QStringLiteral("Could not fetch the checksum: %1").arg(reply->errorString()));
    return;
  }
  // 内容は通常 "<hex> <filename>\n" 形式。最初のトークンを 16 進とみなす。
  const QString body = QString::fromUtf8(reply->read(4096)).trimmed();
  const int sep = body.indexOf(QRegularExpression(QStringLiteral("\\s")));
  m_expectedSha256 = (sep > 0 ? body.left(sep) : body).toLower();
  if (!isSha256Hex(m_expectedSha256)) {
    m_state = State::Idle;
    m_expectedSha256.clear();
    emit finished(false, QStringLiteral("The checksum file is malformed"));
    return;
  }
  beginDownload();
}

void UpdateDownloader::beginDownload() {
  m_state = State::Downloading;
  emit phaseChanged(tr("Downloading update..."));

  QNetworkRequest req{QUrl(m_asset.downloadUrl)};
  req.setHeader(QNetworkRequest::UserAgentHeader, QString::fromLatin1(kUserAgent));
  req.setAttribute(QNetworkRequest::RedirectPolicyAttribute,
                   QNetworkRequest::NoLessSafeRedirectPolicy);
  // 大きい (数十 MB) ことが多いので timeout は長めに
  req.setTransferTimeout(0);  // 無効化 (進捗で死活判定する)

  m_reply = m_nam->get(req);
  // ストリームを .part に流す
  // 既存があれば一旦削除
  QFile::remove(m_downloadTmpPath);

  connect(m_reply, &QNetworkReply::readyRead, this,
          &UpdateDownloader::onAssetReadyRead);
  connect(m_reply, &QNetworkReply::downloadProgress, this,
          &UpdateDownloader::onAssetDownloadProgress);
  connect(m_reply, &QNetworkReply::finished, this,
          &UpdateDownloader::onAssetFinished);
}

void UpdateDownloader::onAssetReadyRead() {
  if (!m_reply) return;
  // append mode で書き出し
  QFile out(m_downloadTmpPath);
  if (!out.open(QIODevice::WriteOnly | QIODevice::Append)) return;
  out.write(m_reply->readAll());
  out.close();
}

void UpdateDownloader::onAssetDownloadProgress(qint64 received, qint64 total) {
  m_receivedBytes = received;
  if (total > 0) m_totalBytes = total;
  emit progress(received, m_totalBytes);
}

void UpdateDownloader::onAssetFinished() {
  if (!m_reply) return;
  QNetworkReply* reply = m_reply;
  m_reply = nullptr;

  if (reply->error() != QNetworkReply::NoError) {
    const QString err = reply->errorString();
    reply->deleteLater();
    QFile::remove(m_downloadTmpPath);
    m_state = State::Idle;
    emit finished(false,
      QStringLiteral("Download failed: %1").arg(err));
    return;
  }
  // 残りバッファ flush
  QFile out(m_downloadTmpPath);
  if (out.open(QIODevice::WriteOnly | QIODevice::Append)) {
    out.write(reply->readAll());
    out.close();
  }
  reply->deleteLater();

  // .part → 本ファイル名に rename (atomic on same FS)
  QFile::remove(m_savePath);
  if (!QFile::rename(m_downloadTmpPath, m_savePath)) {
    m_state = State::Idle;
    emit finished(false,
      QStringLiteral("Could not save downloaded file to %1").arg(m_savePath));
    return;
  }

  // SHA256 検証
  m_state = State::Verifying;
  emit phaseChanged(tr("Verifying download..."));
  if (!verifySha256()) {
    QFile::remove(m_savePath);
    m_state = State::Idle;
    emit finished(false, QStringLiteral("SHA256 verification failed"));
    return;
  }

  if (!m_installEnabled) {
    // テスト用パス: 保存して終わるだけ
    m_state = State::Idle;
    emit finished(true, QString());
    return;
  }

#if defined(Q_OS_MACOS)
  // SHA-256 は同じリリースから取るので、リリース自体が差し替えられた場合は
  // 防げない。macOS では中の farman.app が今の farman と同じ Developer ID で
  // 署名されているかも確かめる (Windows / Linux の配布物は未署名)。
  emit phaseChanged(tr("Verifying signature..."));
  const QString currentApp = runningAppBundlePath();
  const QString sigError = verifyMacDmgSignature(
    m_savePath, updateCacheDir(),
    currentApp.isEmpty() ? QString() : codeSignTeamId(currentApp), m_releaseVersion);
  if (!sigError.isEmpty()) {
    Logger::instance().error(QStringLiteral("Update signature check failed: %1")
                               .arg(sigError));
    QFile::remove(m_savePath);
    m_state = State::Idle;
    emit finished(false, sigError);
    return;
  }
#endif

  // インストール起動
  m_state = State::Installing;
  emit phaseChanged(tr("Launching installer..."));
  runInstall();
}

bool UpdateDownloader::verifySha256() {
  // 期待値が無い = 検証できないので失敗扱い (start / onSha256Finished で弾く
  // ので通常ここには来ない)。
  if (!isSha256Hex(m_expectedSha256)) return false;
  QFile f(m_savePath);
  if (!f.open(QIODevice::ReadOnly)) return false;
  QCryptographicHash hash(QCryptographicHash::Sha256);
  if (!hash.addData(&f)) return false;
  const QString got = hash.result().toHex().toLower();
  return got == m_expectedSha256;
}

void UpdateDownloader::runInstall() {
  // プラットフォーム別の install 経路。実体は別関数に切り出した方が読みやすい
  // が、まずは一直線で書く。すべての分岐で「正常 → 自プロセス終了 を呼出側に
  // 委ねる (finished(true) を emit)」、「失敗 → finished(false, reason)」。

#if defined(Q_OS_MACOS)
  // DMG を mount → /Volumes/farman/farman.app を /Applications/ にコピー →
  // unmount → 自プロセス終了。
  // ヘルパースクリプトを QProcess::startDetached で起動し、本体は終了する。
  // /Applications への書込みは管理者権限が必要なケースもあるが、ユーザー
  // 領域 (~/Applications) は無権限で書ける。まず /Applications にチャレンジ
  // して落ちたらホームに fallback。
  // シェルスクリプトを worktree 外に書き出して bash で実行する形に。
  const QString dmgPath = m_savePath;
  // スクリプト中に `)"` が出てくるので raw string の区切りに BASH を付ける。
  // 注意: MSVC はこの #if が偽のとき raw string を認識せず、行頭 `#` の行を
  // ディレクティブとして読む。`# ` 直後の語に全角の句読点 (、。) を続けると
  // C3872 で Windows ビルドが落ちるので、語の後は半角スペースか記号で区切る。
  const QString script = QStringLiteral(R"BASH(#!/bin/bash
set -e
# パスと期待する Team ID は引数で受け取る (スクリプト本文に埋め込むとクォートを
# 壊せるため)
DMG="$1"
EXPECTED_TEAM="$2"
EXPECTED_VERSION="$3"
# 自分自身 (farman プロセス) が終了するのを待ってからインストール開始。
# Mac は実行中の .app を上書きすると pid 不整合になるため。
sleep 2
# 専用の空ディレクトリにマウントする (`hdiutil attach` の出力からマウント先を
# 拾う方式だと 同名ボリュームが既にあるとき "/Volumes/farman 1" の空白で切れて
# 別の DMG の farman.app をコピーしてしまう)
MOUNT=$(/usr/bin/mktemp -d "${TMPDIR:-/tmp}/farman-update.XXXXXX")
cleanup() { /usr/bin/hdiutil detach "$MOUNT" -quiet >/dev/null 2>&1 || true; rmdir "$MOUNT" 2>/dev/null || true; }
trap cleanup EXIT
/usr/bin/hdiutil attach -nobrowse -noautoopen -readonly -mountpoint "$MOUNT" "$DMG" >/dev/null
APP_SRC="$MOUNT/farman.app"
# farman 側でも確認済みだが、差し替えの直前にもう一度署名を確かめる。
# Apple 発行の Developer ID Application 証明書で、Team ID が一致するものだけ通す。
case "$EXPECTED_TEAM" in
  [A-Z0-9][A-Z0-9][A-Z0-9][A-Z0-9][A-Z0-9][A-Z0-9][A-Z0-9][A-Z0-9][A-Z0-9][A-Z0-9]) ;;
  *) echo "invalid expected team: $EXPECTED_TEAM"; exit 1 ;;
esac
/usr/bin/codesign --verify --deep --strict -R "=anchor apple generic and certificate 1[field.1.2.840.113635.100.6.2.6] exists and certificate leaf[field.1.2.840.113635.100.6.1.13] exists and certificate leaf[subject.OU] = \"$EXPECTED_TEAM\"" "$APP_SRC"
VER=$(/usr/libexec/PlistBuddy -c "Print :CFBundleShortVersionString" "$APP_SRC/Contents/Info.plist")
if [ -z "$EXPECTED_VERSION" ] || [ "$VER" != "$EXPECTED_VERSION" ]; then
  echo "version mismatch: $VER (expected $EXPECTED_VERSION)"; exit 1
fi
APP_DST_SYSTEM="/Applications/farman.app"
APP_DST_USER="$HOME/Applications/farman.app"
if [ -w /Applications ] || [ ! -e /Applications ]; then
  DST="$APP_DST_SYSTEM"
else
  mkdir -p "$HOME/Applications"
  DST="$APP_DST_USER"
fi
# 先に隣へコピーしてから差し替える (コピーに失敗しても今のアプリが消えない)。
NEW="$DST.new.$$"
rm -rf "$NEW"
/bin/cp -R "$APP_SRC" "$NEW"
rm -rf "$DST"
mv "$NEW" "$DST"
# 新版を起動 (任意)
/usr/bin/open "$DST"
)BASH");

  const QString scriptPath = updateCacheDir() + QStringLiteral("/install-mac.sh");
  QFile sf(scriptPath);
  if (!sf.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
    m_state = State::Idle;
    emit finished(false,
      QStringLiteral("Could not write install script to %1").arg(scriptPath));
    return;
  }
  sf.write(script.toUtf8());
  sf.close();
  QFile::setPermissions(scriptPath,
    QFile::ReadOwner | QFile::WriteOwner | QFile::ExeOwner |
    QFile::ReadGroup | QFile::ExeGroup |
    QFile::ReadOther | QFile::ExeOther);

  const QString currentApp = runningAppBundlePath();
  const QString expectedTeam =
    currentApp.isEmpty() ? QString() : codeSignTeamId(currentApp);
  if (!QProcess::startDetached(QStringLiteral("/bin/bash"),
                                { scriptPath, dmgPath, expectedTeam, m_releaseVersion })) {
    m_state = State::Idle;
    emit finished(false, QStringLiteral("Failed to launch install script"));
    return;
  }
  m_state = State::Idle;
  emit finished(true, QString());

#elif defined(Q_OS_WIN)
  // Windows: Inno Setup の setup.exe を起動するだけ。インストーラ側で
  // 既存 farman プロセスを終了させる責任を持つか (or ユーザー手動)、
  // farman 側で先に exit する。ここでは startDetached で投げて呼出側に
  // 終了を任せる。
  if (!QProcess::startDetached(m_savePath, {})) {
    m_state = State::Idle;
    emit finished(false, QStringLiteral("Failed to launch installer"));
    return;
  }
  m_state = State::Idle;
  emit finished(true, QString());

#elif defined(Q_OS_LINUX)
  // Linux AppImage: 現在の AppImage パスを取得して新版で置換 → 自プロセス終了
  // 後に新版を nohup で起動。
  //
  // 重要: AppImage は実行時に /tmp/.mount_xxx/ にマウントされ、その中の
  // usr/bin/farman が走るため QCoreApplication::applicationFilePath() は
  // マウント先内部の "/tmp/.mount_xxx/usr/bin/farman" を返す。これを mv で
  // 上書きしてもユーザーが本来持っている .AppImage ファイルは変わらない。
  // AppImage ランタイムは本物の AppImage パスを `$APPIMAGE` 環境変数で
  // 教えてくれるので、まずそれを優先する。
  // (AppImage 以外の経路 (例: .deb で /opt/farman/ に展開) で起動された
  //  場合は $APPIMAGE が無いので applicationFilePath() にフォールバック。
  //  ただし deb 経由のアップデートは sudo が要るので失敗する見込み。
  //  その場合スクリプトのログを <キャッシュ>/updates/install-linux.log に残してユーザーが
  //  手動対処できるようにする。)
  QString currentApp = qEnvironmentVariable("APPIMAGE");
  if (currentApp.isEmpty()) {
    currentApp = QCoreApplication::applicationFilePath();
  }
  // Raw string にカスタム delimiter (BASH) を付ける理由:
  // 既定の R"(...)" だと「閉じデリミタ = )"」になり、スクリプト中の
  // `not an AppImage?)"` の `)"` で文字列が早期終了する (GCC は厳格に
  // 検出してエラー、Clang はなぜか通す)。R"BASH(...)BASH" にすれば
  // 閉じデリミタは `)BASH"` のみとなり、シェル中の `)"` シーケンスを
  // 安全に含められる。
  const QString script = QStringLiteral(R"BASH(#!/bin/bash
# パスは引数で受け取る (スクリプト本文に埋め込むとクォートを壊せるため)。
# ログは誰でも書ける /tmp ではなく、ユーザーのキャッシュ領域に置く。
NEW="$1"
TARGET="$2"
exec >"$3" 2>&1
echo "[$(date)] farman update: NEW=$NEW TARGET=$TARGET"
sleep 2
if [ ! -f "$NEW" ]; then
  echo "ERROR: new AppImage not found at $NEW"
  exit 1
fi
chmod +x "$NEW" || { echo "ERROR: chmod on NEW failed"; exit 1; }
if ! mv -f "$NEW" "$TARGET"; then
  echo "ERROR: mv -f \"$NEW\" \"$TARGET\" failed (permission? not an AppImage?)"
  exit 1
fi
chmod +x "$TARGET"
echo "OK: replaced $TARGET, relaunching"
nohup "$TARGET" >/dev/null 2>&1 &
)BASH");
  const QString logPath = updateCacheDir() + QStringLiteral("/install-linux.log");

  const QString scriptPath = updateCacheDir() + QStringLiteral("/install-linux.sh");
  QFile sf(scriptPath);
  if (!sf.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
    m_state = State::Idle;
    emit finished(false,
      QStringLiteral("Could not write install script to %1").arg(scriptPath));
    return;
  }
  sf.write(script.toUtf8());
  sf.close();
  QFile::setPermissions(scriptPath,
    QFile::ReadOwner | QFile::WriteOwner | QFile::ExeOwner |
    QFile::ReadGroup | QFile::ExeGroup |
    QFile::ReadOther | QFile::ExeOther);

  Logger::instance().info(
    QStringLiteral("Linux update: NEW=%1, TARGET=%2 (APPIMAGE=%3)")
      .arg(m_savePath, currentApp,
           qEnvironmentVariable("APPIMAGE", QStringLiteral("<unset>"))));

  if (!QProcess::startDetached(QStringLiteral("/bin/bash"),
                               { scriptPath, m_savePath, currentApp, logPath })) {
    m_state = State::Idle;
    emit finished(false, QStringLiteral("Failed to launch install script"));
    return;
  }
  m_state = State::Idle;
  emit finished(true, QString());

#else
  m_state = State::Idle;
  emit finished(false, QStringLiteral("Unsupported platform for install"));
#endif
}

} // namespace Farman
