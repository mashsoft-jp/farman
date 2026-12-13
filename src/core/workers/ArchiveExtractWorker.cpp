#include "ArchiveExtractWorker.h"
#include "core/ArchiveDispatcher.h"
#include "core/ArchiveEntryName.h"
#include "core/IArchivePlugin.h"
#include "utils/ArchivePath.h"
#include "utils/FsLink.h"
#include "utils/Quarantine.h"
#include <QDir>
#include <QHash>
#include <QSet>
#include <QFileInfo>
#include <QString>
#include <archive.h>
#include <archive_entry.h>

namespace Farman {

namespace {

// archive の中から writer (disk) へ 1 エントリ分のデータをコピー
bool copyData(struct archive* src, struct archive* dst) {
  const void* buf = nullptr;
  size_t  size = 0;
  la_int64_t offset = 0;
  while (true) {
    const int r = archive_read_data_block(src, &buf, &size, &offset);
    if (r == ARCHIVE_EOF) return true;
    if (r < ARCHIVE_OK)   return false;
    if (archive_write_data_block(dst, buf, size, offset) < ARCHIVE_OK) {
      return false;
    }
  }
}

#ifdef Q_OS_WIN
// QString → const wchar_t* の薄いヘルパ。Windows では QString の utf16()
// をそのまま wchar_t* として扱える (Windows の wchar_t は 16-bit)。
inline const wchar_t* asWChar(const QString& s) {
  return reinterpret_cast<const wchar_t*>(s.utf16());
}
#endif

} // anonymous namespace

ArchiveExtractWorker::ArchiveExtractWorker(const QString& archivePath,
                                           const QString& outputDir,
                                           const QString& password,
                                           QObject*       parent)
  : WorkerBase(parent)
  , m_archivePath(archivePath)
  , m_outputDir(outputDir)
  , m_password(password) {
}

void ArchiveExtractWorker::run() {
  // 展開先ディレクトリを確保
  QDir().mkpath(m_outputDir);

  // 出力ディレクトリの実体パス解決 (下の libarchive 経路と共通)。
  QString outputDir = QFileInfo(m_outputDir).canonicalFilePath();
  if (outputDir.isEmpty()) outputDir = m_outputDir;

  // 上書き確認ダイアログの「元」に出す表記 (アーカイブ名: 中のパス)。
  const QString archiveFileName = QFileInfo(m_archivePath).fileName();
  auto entryLabel = [&archiveFileName](const QString& inner) {
    return archiveFileName + QStringLiteral(": ") + inner;
  };

  // ダウンロード由来の印 (quarantine / Mark-of-the-Web) を展開物に引き継ぐ。
  const QByteArray quarantine = Quarantine::read(m_archivePath);
  QSet<QString> quarantineDone;
  // この展開で書き出した通常ファイル: 本来の展開先パス → 実際に書いたパス
  // (リネームした場合は新しい名前)。ハードリンクのリンク先の解決に使う。
  QHash<QString, QString> written;

  // ── アーカイブプラグイン委譲 (全展開) ──────────
  // 拡張子をアーカイブプラグイン (例 lzh) が所有していれば、エントリ列挙 →
  // 1 件ずつ extractEntry で書き出す。Zip Slip 防御は safeJoinExtractPath
  // (ホスト側) で担保する。
  if (IArchivePlugin* plugin =
        ArchiveDispatcher::instance().pluginForPath(m_archivePath)) {
    ArchiveListResult res = plugin->listEntries(m_archivePath);
    if (!res.ok) {
      emit errorOccurred(m_archivePath,
        res.error.isEmpty() ? tr("Failed to read archive") : res.error);
      emit finished(false);
      return;
    }
    int fileCount = 0;
    for (const ArchiveEntry& e : res.entries) if (!e.isDir) ++fileCount;

    WorkerProgress progress;
    progress.filesDone  = 0;
    progress.filesTotal = fileCount;
    progress.processed  = 0;
    progress.total      = -1;

    bool success = true;
    for (const ArchiveEntry& e : res.entries) {
      if (isCancelled()) { success = false; break; }
      const QString destPath =
        ArchivePath::safeJoinExtractPath(outputDir, e.pathInArchive);
      if (destPath.isEmpty()) {
        emit errorOccurred(e.pathInArchive,
          QStringLiteral("Refused unsafe archive entry path: %1")
            .arg(e.pathInArchive));
        success = false;
        continue;
      }
      // 既存のファイルとぶつかったらコピーと同じ上書き確認をする。
      QString writePath = destPath;
      QString conflictError;
      const ExtractTarget target = resolveExtractTarget(
        entryLabel(e.pathInArchive), outputDir, writePath, e.isDir, &conflictError);
      if (target == ExtractTarget::Cancel) { requestCancel(); success = false; break; }
      if (target == ExtractTarget::Skip) continue;
      if (target == ExtractTarget::Error) {
        emit errorOccurred(e.pathInArchive, conflictError);
        success = false;
        continue;
      }
      if (e.isDir) {
        QDir().mkpath(writePath);
        Quarantine::applyWithParents(writePath, outputDir, quarantine, &quarantineDone);
        continue;
      }
      progress.currentFile = writePath;
      emit progressUpdated(progress);
      if (!plugin->extractEntry(m_archivePath, e.pathInArchive, writePath,
                                m_password)) {
        emit errorOccurred(writePath, tr("Failed to extract: %1").arg(writePath));
        success = false;
        break;
      }
      Quarantine::applyWithParents(writePath, outputDir, quarantine, &quarantineDone);
      ++progress.filesDone;
      emit progressUpdated(progress);
    }
    emit finished(success && !isCancelled());
    return;
  }

  // outputDir は上で canonicalFilePath 済み。macOS の `/tmp` (→ /private/tmp)
  // のように上位コンポーネントが symlink だと ARCHIVE_EXTRACT_SECURE_SYMLINKS
  // が書き込みを全拒否するため、実体パスに解決してから libarchive に渡す。

  struct archive* src = archive_read_new();
  archive_read_support_format_all(src);
  archive_read_support_filter_all(src);
  // 暗号化エントリ用パスワード (空文字は無視される)。
  if (!m_password.isEmpty()) {
    archive_read_add_passphrase(src, m_password.toUtf8().constData());
  }

  // Windows では archive_read_open_filename (char*) が ANSI 解釈なので、
  // 日本語パス (例: OneDrive\ドキュメント) や OneDrive 配下が開けない。
  // wchar_t* 版を使えば QString の UTF-16 表現をそのまま渡せる。
#ifdef Q_OS_WIN
  const int openResult = archive_read_open_filename_w(src, asWChar(m_archivePath), 64 * 1024);
#else
  const int openResult = archive_read_open_filename(src,
                          m_archivePath.toUtf8().constData(), 64 * 1024);
#endif
  if (openResult != ARCHIVE_OK) {
    emit errorOccurred(m_archivePath,
                       QString::fromUtf8(archive_error_string(src)));
    archive_read_free(src);
    emit finished(false);
    return;
  }

  // エントリ名の文字コードは形式ごとの設定 (空 = 自動判別)。ループ内で
  // 毎回引かないよう、ここで 1 回だけ引く。
  const QString nameEncoding =
    filenameEncodingFor(QFileInfo(m_archivePath).fileName());

  struct archive* dst = archive_write_disk_new();
  // SECURE_SYMLINKS: 出力パス上にユーザーが書き込めない symlink があったら
  // 展開を拒否する。これがないと「先に link/ → /tmp/x を仕込み、後続で
  // link/foo を展開して /tmp/x/foo を書く」式の Zip Slip が成立する。
  // PERM / ACL / FFLAGS は付けない。付けるとアーカイブの値どおりに復元され、
  // umask を無視した 0777 や setuid / setgid、消せないファイル (uchg や拒否
  // ACL) を作られる。付けなければ libarchive は umask を適用し、setuid /
  // setgid / sticky を落とす (実行ビットは残る)。
  archive_write_disk_set_options(dst,
    ARCHIVE_EXTRACT_TIME |
    ARCHIVE_EXTRACT_SECURE_SYMLINKS | ARCHIVE_EXTRACT_NO_OVERWRITE);
  archive_write_disk_set_standard_lookup(dst);

  WorkerProgress progress;
  progress.filesDone  = 0;
  progress.filesTotal = 0;  // 事前には不明
  progress.processed  = 0;
  progress.total      = -1;

  bool success = true;
  struct archive_entry* entry = nullptr;
  while (true) {
    if (isCancelled()) { success = false; break; }

    const int r = archive_read_next_header(src, &entry);
    if (r == ARCHIVE_EOF) break;
    if (r < ARCHIVE_WARN) {
      // 致命エラー: libarchive のエラーメッセージを伝えて中断する
      // (壊れたアーカイブを「途中まで成功」扱いにしない)。
      emit errorOccurred(m_archivePath,
                         QString::fromUtf8(archive_error_string(src)));
      success = false; break;
    }
    if (r < ARCHIVE_OK) continue;  // 警告は黙って次へ

    // 出力パスを outputDir 配下へ書き換える。
    // エントリ名は UTF-8 フラグ無しの CP932 (Shift-JIS) zip でも文字化けしない
    // よう共通ヘルパで判定して QString 化する。宛先 path も下でこの UTF-8 /
    // wchar_t からセットするので、write-disk 段で日本語ファイル名が化けない。
    const QString origName = decodeArchiveEntryName(entry, nameEncoding);
    // Zip Slip 対策: `..` / 絶対パス / outputDir を抜け出すエントリは拒否。
    // 危険エントリを 1 件でも含むアーカイブは「正常終了」にせず、操作全体を
    // 失敗扱いにする (UI 側で errorOccurred を表示しなくても、最終的な
    // finished(success=false) でユーザーに失敗が伝わる)。
    QString destPath = ArchivePath::safeJoinExtractPath(outputDir, origName);
    if (destPath.isEmpty()) {
      emit errorOccurred(origName,
        QStringLiteral("Refused unsafe archive entry path: %1").arg(origName));
      success = false;
      continue;
    }
    // ハードリンク: リンク先 (アーカイブ内パス) を、この展開で実際に書き出した
    // ファイルの最終パスへ写像する。libarchive はリンク先を検証せず link(2) に
    // 渡すので、そのままでは展開先の外や展開先に元からあったファイル (ユーザーの
    // 既存ファイル) へリンクされ、データ付きのハードリンクならその中身を書き換え
    // られる。この展開で書いていない (スキップした・存在しない) リンク先は拒否する。
    // 検証は上書き確認 (既存の削除) より前に済ませる。
    const QString linkName = decodeArchiveHardlinkName(entry, nameEncoding);
    QString linkFinal;
    if (!linkName.isNull()) {
      const QString linkDest = ArchivePath::safeJoinExtractPath(outputDir, linkName);
      linkFinal = linkDest.isEmpty() ? QString() : written.value(linkDest);
      if (linkFinal.isEmpty() || FsLink::isLink(linkFinal)
          || FsLink::hasLinkInParents(outputDir, linkFinal)) {
        emit errorOccurred(origName,
          QStringLiteral("Refused unsafe hard link target: %1").arg(linkName));
        success = false;
        continue;
      }
    }
    const QString origDest = destPath;
    // 既存のファイルとぶつかったらコピーと同じ上書き確認をする (以前は
    // libarchive が黙って置き換えていた)。リネームなら destPath が変わる。
    {
      QString conflictError;
      const ExtractTarget target = resolveExtractTarget(
        entryLabel(origName), outputDir, destPath,
        archive_entry_filetype(entry) == AE_IFDIR, &conflictError);
      if (target == ExtractTarget::Cancel) { requestCancel(); success = false; break; }
      if (target == ExtractTarget::Skip) continue;
      if (target == ExtractTarget::Error) {
        emit errorOccurred(origName, conflictError);
        success = false;
        continue;
      }
    }
#ifdef Q_OS_WIN
    archive_entry_copy_pathname_w(entry, asWChar(destPath));
#else
    archive_entry_set_pathname(entry, destPath.toUtf8().constData());
#endif
    if (!linkName.isNull()) {
      if (archive_entry_size(entry) > 0) {
        // データ付きのハードリンクはリンクせず、普通のファイルとして書く
        // (リンクすると、データでリンク先の中身が書き換わる)。
        archive_entry_set_hardlink(entry, nullptr);
      } else {
        setArchiveEntryHardlink(entry, linkFinal);
      }
    }

    progress.currentFile = destPath;
    emit progressUpdated(progress);

    const int hr = archive_write_header(dst, entry);
    if (hr < ARCHIVE_OK) {
      emit errorOccurred(destPath,
                         QString::fromUtf8(archive_error_string(dst)));
      if (hr < ARCHIVE_WARN) { success = false; break; }
    } else if (archive_entry_size(entry) > 0) {
      if (!copyData(src, dst)) {
        emit errorOccurred(destPath,
                           QString::fromUtf8(archive_error_string(dst)));
        success = false;
        break;
      }
    }
    if (archive_write_finish_entry(dst) < ARCHIVE_OK) {
      emit errorOccurred(destPath,
                         QString::fromUtf8(archive_error_string(dst)));
      success = false;
      break;
    }
    // ハードリンクのリンク先にできるのは、この展開で書いた通常ファイルだけ。
    if (hr >= ARCHIVE_OK && archive_entry_filetype(entry) == AE_IFREG) {
      written.insert(origDest, destPath);
    }
    // シンボリックリンク自体には付けない (リンク先を書き換えないため)。
    if (archive_entry_filetype(entry) != AE_IFLNK) {
      Quarantine::applyWithParents(destPath, outputDir, quarantine, &quarantineDone);
    }

    ++progress.filesDone;
    emit progressUpdated(progress);
  }

  archive_read_close(src);
  archive_read_free(src);
  archive_write_close(dst);
  archive_write_free(dst);

  emit finished(success && !isCancelled());
}

} // namespace Farman
