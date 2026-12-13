#include "ArchiveDispatcher.h"
#include "Logger.h"
#include "settings/Settings.h"
#include "utils/PluginCompat.h"

#include <QCoreApplication>
#include <QFileInfo>
#include <QJsonObject>
#include <QPluginLoader>
#include <limits>

namespace Farman {

namespace {
// ビルド時に埋め込まれた farman 本体のバージョン文字列 (例 "0.9.9")。
QString hostVersion() {
#ifdef FARMAN_VERSION
  return QStringLiteral(QT_STRINGIFY(FARMAN_VERSION));
#else
  return QString();
#endif
}
} // namespace

ArchiveDispatcher& ArchiveDispatcher::instance() {
  static ArchiveDispatcher inst;
  return inst;
}

ArchiveDispatcher::ArchiveDispatcher(QObject* parent) : QObject(parent) {}

QStringList ArchiveDispatcher::bundledArchiveDirectories() const {
  QStringList dirs;
  const QString appDirPath = QCoreApplication::applicationDirPath();

  // 同梱プラグインは「同梱」扱いで外部プラグイン許可の設定を経ずに読み込む
  // ため、探索先は各 OS の配布物が実際にプラグインを置く場所だけに絞る。
  // 以前は全 OS で <exe>/../plugins/archives も探していたが、Windows の
  // ポータブル版を Downloads などに展開すると、その親 (誰でも置けるフォルダ)
  // に置かれた DLL が読み込まれてしまう。
#if defined(Q_OS_MAC)
  // .app バンドル内 (Contents/PlugIns/archives) のみ。
  QDir macBundleDir(appDirPath);
  if (macBundleDir.dirName() == QLatin1String("MacOS")
      && macBundleDir.cdUp()
      && macBundleDir.cd(QStringLiteral("PlugIns"))) {
    dirs.append(macBundleDir.filePath(QStringLiteral("archives")));
  }
#elif defined(Q_OS_WIN)
  // exe と同じフォルダの plugins\archives のみ。
  dirs.append(QDir(appDirPath).filePath(QStringLiteral("plugins/archives")));
#else
  // 開発ビルド (build/plugins/archives) と、AppImage などの FHS 配置
  // (usr/bin/farman → usr/plugins/archives)。親を見るのは exe が bin/ に
  // あるときだけ。
  dirs.append(QDir(appDirPath).filePath(QStringLiteral("plugins/archives")));
  // 親を見るのは AppImage (…/usr/bin) と .deb (/opt/farman/bin) の配置だけ。
  // `~/bin/farman` のような置き方で `~/plugins` を同梱扱いで読まないように。
  QDir parentDir(appDirPath);
  if (parentDir.dirName() == QLatin1String("bin") && parentDir.cdUp()
      && (parentDir.dirName() == QLatin1String("usr")
          || parentDir.absolutePath() == QLatin1String("/opt/farman"))) {
    dirs.append(parentDir.filePath(QStringLiteral("plugins/archives")));
  }
#endif
  dirs.removeDuplicates();
  return dirs;
}

void ArchiveDispatcher::registerBundledPlugins() {
  const QStringList candidates = bundledArchiveDirectories();
  for (const QString& path : candidates) {
    const QDir dir(path);
    if (dir.exists()) {
      loadPluginsFromDirectory(dir, ArchivePluginRecord::Origin::Bundled);
      return;
    }
  }
  Logger::instance().info(
    QStringLiteral("ArchivePlugins: bundled archive plugin directory not found (%1)")
      .arg(candidates.join(QStringLiteral(", "))));
}

void ArchiveDispatcher::loadPlugins(const QDir& pluginDir) {
  loadPluginsFromDirectory(pluginDir, ArchivePluginRecord::Origin::External);
}

void ArchiveDispatcher::loadPluginsFromDirectory(
    const QDir& pluginDir, ArchivePluginRecord::Origin origin) {
  if (!pluginDir.exists()) {
    Logger::instance().info(
      QStringLiteral("ArchivePlugins: directory not found, skipping (%1)")
        .arg(pluginDir.absolutePath()));
    return;
  }

  QStringList filters;
  filters << "*.so" << "*.dylib" << "*.dll";
  const QFileInfoList files = pluginDir.entryInfoList(filters, QDir::Files);

  for (const QFileInfo& fileInfo : files) {
    ArchivePluginRecord rec;
    rec.origin   = origin;
    rec.filePath = fileInfo.absoluteFilePath();

    auto loader = std::make_shared<QPluginLoader>(rec.filePath);

    // Qt プラグインのメタデータ (IID) を持たないファイルは Qt プラグインでは
    // ない (依存ネイティブ DLL 等)。一覧に紛れないよう静かにスキップする。
    if (loader->metaData().value(QStringLiteral("IID")).toString().isEmpty()) {
      Logger::instance().info(
        QStringLiteral("ArchivePlugins: skipping non-plugin library %1")
          .arg(fileInfo.fileName()));
      continue;
    }

    // 外部プラグインは、設定「外部プラグインの読込みを許可する」が OFF のとき
    // 実体化しない (dlopen による初期化コード実行を避ける)。ViewerDispatcher と
    // 同様、ファイル名だけを「ブロック中」として一覧に残す。
    if (origin == ArchivePluginRecord::Origin::External
        && !Settings::instance().allowExternalPlugins()) {
      rec.loaded = false;
      rec.blockedExternalDisabled = true;
      rec.pluginName = fileInfo.fileName();
      rec.errorReason =
        tr("External plugins are disabled (enable in Settings > Plugins)");
      m_records.append(rec);
      Logger::instance().info(
        QStringLiteral("ArchivePlugins: external plugin not loaded (allowExternalPlugins=off): %1")
          .arg(fileInfo.fileName()));
      continue;
    }

    // 必要本体バージョンのゲート (ロード前)。メタデータの "MinHostVersion" を
    // 本体バージョンが満たさなければ instance() を呼ばずにスキップする
    // (ViewerDispatcher と同じ方針。dlopen 失敗の難解なメッセージを避ける)。
    const QString minHostVersion = loader->metaData()
                                       .value(QStringLiteral("MetaData"))
                                       .toObject()
                                       .value(QStringLiteral("MinHostVersion"))
                                       .toString();
    if (!hostSatisfiesMinVersion(hostVersion(), minHostVersion)) {
      rec.loaded      = false;
      rec.pluginName  = fileInfo.fileName();
      rec.errorReason = tr("This plugin requires farman %1 or later (current %2).")
                            .arg(minHostVersion, hostVersion());
      m_records.append(rec);
      Logger::instance().warn(
        QStringLiteral("ArchivePlugins: %1 requires farman >= %2 (current %3); skipped")
          .arg(fileInfo.fileName(), minHostVersion, hostVersion()));
      continue;
    }

    QObject* obj = loader->instance();
    if (!obj) {
      rec.loaded      = false;
      rec.errorReason = loader->errorString();
      // dyld 等のメッセージだけでは分かりにくいので、推定した原因の案内を添える
      // (隔離属性を剥がすことはしない。SPEC「プラグインのインストール」)。
      if (origin == ArchivePluginRecord::Origin::External) {
        switch (classifyPluginLoadError(rec.errorReason)) {
          case PluginLoadFailure::CodeSigning:
            rec.errorReason += QLatin1Char('\n')
              + tr("macOS blocked this plugin: it is not signed / notarized, or it "
                   "is quarantined because it was downloaded from the internet.");
            break;
          case PluginLoadFailure::MissingDependency:
            rec.errorReason += QLatin1Char('\n')
              + tr("A library this plugin depends on was not found. The plugin may "
                   "have been built for a different farman / Qt (plugins built for "
                   "the released app do not load in a development build).");
            break;
          case PluginLoadFailure::Other:
            break;
        }
      }
      m_records.append(rec);
      loader->unload();
      Logger::instance().warn(
        QStringLiteral("ArchivePlugins: failed to load %1 (%2)")
          .arg(fileInfo.fileName(), rec.errorReason));
      continue;
    }

    IArchivePlugin* plugin = qobject_cast<IArchivePlugin*>(obj);
    if (!plugin) {
      rec.loaded      = false;
      rec.errorReason = tr("Not an IArchivePlugin (wrong IID?)");
      m_records.append(rec);
      loader->unload();
      Logger::instance().warn(
        QStringLiteral("ArchivePlugins: %1 is not IArchivePlugin (wrong IID?)")
          .arg(fileInfo.fileName()));
      continue;
    }

    rec.pluginId            = plugin->pluginId();
    rec.pluginName          = plugin->pluginName();
    rec.version             = plugin->version();
    rec.author              = plugin->author();
    rec.authorUrl           = plugin->authorUrl();
    rec.supportedExtensions = plugin->supportedExtensions();
    rec.priority            = plugin->priority();

    // 同梱ディレクトリ (exe 隣の plugins/archives 等) に置かれていても、外部
    // 優先度域 (0〜9999) を名乗るプラグインは第三者製とみなして External に
    // 再分類する。同梱公式は 10000+ の予約域を使う規約なので、これにより
    // 「同梱ディレクトリに置けば外部プラグイン許可トグルを回避できる」穴を塞ぐ
    // (トグル + author 必須が適用される)。
    if (origin == ArchivePluginRecord::Origin::Bundled
        && rec.priority >= 0 && rec.priority <= 9999) {
      rec.origin = ArchivePluginRecord::Origin::External;
      if (!Settings::instance().allowExternalPlugins()) {
        rec.loaded = false;
        rec.blockedExternalDisabled = true;
        rec.errorReason =
          tr("External plugins are disabled (enable in Settings > Plugins)");
        m_records.append(rec);
        loader->unload();
        Logger::instance().info(
          QStringLiteral("ArchivePlugins: third-party plugin in bundled dir not loaded "
                         "(allowExternalPlugins=off): %1").arg(fileInfo.fileName()));
        continue;
      }
    }

    // 外部プラグインのみ検証を強制する (ViewerDispatcher と同基準)。
    // バンドル公式プラグインは priority 10000+ の予約域を使うため、
    // 0〜9999 制限や author 必須の対象外とする。
    if (rec.origin == ArchivePluginRecord::Origin::External) {
      // 外部プラグインの優先度は 0〜9999 のみ許可。
      if (rec.priority < 0 || rec.priority > 9999) {
        rec.loaded      = false;
        rec.errorReason =
          tr("Invalid priority %1 (external plugins must use 0-9999)")
            .arg(rec.priority);
        m_records.append(rec);
        loader->unload();
        Logger::instance().warn(
          QStringLiteral("ArchivePlugins: rejected '%1' (%2): priority %3 out of range")
            .arg(rec.pluginId, fileInfo.fileName())
            .arg(rec.priority));
        continue;
      }
      // 外部プラグインは制作者情報 (author) を必須とする。
      if (rec.author.trimmed().isEmpty()) {
        rec.loaded      = false;
        rec.errorReason =
          tr("Missing author information (external plugins must declare author())");
        m_records.append(rec);
        loader->unload();
        Logger::instance().warn(
          QStringLiteral("ArchivePlugins: rejected '%1' (%2): author() is empty")
            .arg(rec.pluginId, fileInfo.fileName()));
        continue;
      }
    }

    // ユーザーが設定で無効化したプラグインは登録しない (ViewerDispatcher と同じ)。
    if (Settings::instance().isArchivePluginDisabled(rec.pluginId)) {
      rec.loaded         = false;
      rec.disabledByUser = true;
      rec.errorReason    = tr("Disabled by user");
      m_records.append(rec);
      loader->unload();
      Logger::instance().info(
        QStringLiteral("ArchivePlugins: disabled '%1' (%2)")
          .arg(rec.pluginId, fileInfo.fileName()));
      continue;
    }

    // initialize() を呼び、失敗したら登録を取り消す。
    if (!plugin->initialize(m_context)) {
      rec.loaded      = false;
      rec.errorReason = tr("initialize() failed");
      m_records.append(rec);
      loader->unload();
      Logger::instance().warn(
        QStringLiteral("ArchivePlugins: '%1' initialize() failed")
          .arg(rec.pluginId));
      continue;
    }

    // QPluginLoader が QObject のライフタイムを管理するので、shared_ptr 側は
    // delete しない deleter を使う。
    m_plugins.append(
      std::shared_ptr<IArchivePlugin>(plugin, [](IArchivePlugin*) {}));
    m_pluginLoaders.append(loader);
    rec.loaded = true;
    m_records.append(rec);
    Logger::instance().info(
      QStringLiteral("ArchivePlugins: loaded '%1' v%2 (%3) exts=[%4] prio=%5")
        .arg(rec.pluginId,
             rec.version.isEmpty() ? QStringLiteral("?") : rec.version,
             fileInfo.fileName(),
             rec.supportedExtensions.join(QLatin1Char(',')))
        .arg(rec.priority));
  }
}

void ArchiveDispatcher::shutdownPlugins() {
  for (const auto& plugin : m_plugins) {
    if (plugin) plugin->shutdown();
  }
  m_plugins.clear();
  for (const auto& loader : m_pluginLoaders) {
    if (loader) loader->unload();
  }
  m_pluginLoaders.clear();
}

IArchivePlugin* ArchiveDispatcher::pluginForPath(const QString& archivePath) const {
  IArchivePlugin* best = nullptr;
  int bestPrio = std::numeric_limits<int>::max();
  for (const auto& plugin : m_plugins) {
    if (!plugin) continue;
    if (!plugin->canHandle(archivePath)) continue;
    if (plugin->priority() < bestPrio) {
      best     = plugin.get();
      bestPrio = plugin->priority();
    }
  }
  return best;
}

QStringList ArchiveDispatcher::registeredDotExtensions() const {
  QStringList out;
  for (const auto& plugin : m_plugins) {
    if (!plugin) continue;
    for (const QString& ext : plugin->supportedExtensions()) {
      if (ext.isEmpty()) continue;
      const QString dotted =
        ext.startsWith(QLatin1Char('.')) ? ext : (QLatin1Char('.') + ext);
      if (!out.contains(dotted, Qt::CaseInsensitive)) out.append(dotted);
    }
  }
  return out;
}

} // namespace Farman
