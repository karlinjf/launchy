#include "app/translator.h"

#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLocale>
#include <QSet>
#include <memory>

#include "app/config_store.h"

namespace launchy {
namespace {

constexpr qint64 kMaxTranslationBytes = 512 * 1024;

std::unique_ptr<JsonTranslator>& ActiveTranslatorStorage() {
  static std::unique_ptr<JsonTranslator> translator;
  return translator;
}

QString& ActiveCodeStorage() {
  static QString code = QStringLiteral("en");
  return code;
}

QStringList ExternalTranslationDirs() {
  QStringList dirs;
  const QString active_dir = ConfigStore::ActiveDataDir();
  if (!active_dir.isEmpty()) {
    dirs.append(active_dir + QStringLiteral("/translations"));
  }
  if (QCoreApplication::instance()) {
    const QString app_dir = QCoreApplication::applicationDirPath();
    if (!app_dir.isEmpty()) {
      const QString candidate = app_dir + QStringLiteral("/translations");
      if (!dirs.contains(candidate)) {
        dirs.append(candidate);
      }
    }
  }
  return dirs;
}

QString FindTranslationFile(const QString& code) {
  if (code.isEmpty() || code.compare(QLatin1StringView("en"),
                                     Qt::CaseInsensitive) == 0) {
    return {};
  }
  // Prefer user-provided override in <ActiveDataDir>/translations or
  // <AppDir>/translations before falling back to embedded :/translations.
  for (const QString& dir : ExternalTranslationDirs()) {
    const QString candidate = dir + u'/' + code + QStringLiteral(".json");
    if (QFileInfo::exists(candidate)) {
      return candidate;
    }
  }
  const QString embedded =
      QStringLiteral(":/translations/") + code + QStringLiteral(".json");
  if (QFile::exists(embedded)) {
    return embedded;
  }
  return {};
}

QString ResolveEffectiveCode(const QString& requested) {
  const QString trimmed = requested.trimmed();
  if (trimmed.isEmpty() ||
      trimmed.compare(QLatin1StringView("system"), Qt::CaseInsensitive) == 0) {
    const QString sys = QLocale::system().name();  // e.g. "ja_JP"
    if (!FindTranslationFile(sys).isEmpty()) {
      return sys;
    }
    const qsizetype sep = sys.indexOf(u'_');
    if (sep > 0) {
      const QString base = sys.left(sep);
      if (!FindTranslationFile(base).isEmpty()) {
        return base;
      }
    }
    return QStringLiteral("en");
  }
  if (!FindTranslationFile(trimmed).isEmpty()) {
    return trimmed;
  }
  const qsizetype sep = trimmed.indexOf(u'_');
  if (sep > 0) {
    const QString base = trimmed.left(sep);
    if (!FindTranslationFile(base).isEmpty()) {
      return base;
    }
  }
  return QStringLiteral("en");
}

}  // namespace

JsonTranslator::JsonTranslator(QObject* parent) : QTranslator(parent) {}

bool JsonTranslator::LoadFromJsonBytes(const QByteArray& data) {
  entries_.clear();
  language_name_.clear();
  QJsonParseError err;
  const QJsonDocument doc = QJsonDocument::fromJson(data, &err);
  if (err.error != QJsonParseError::NoError || !doc.isObject()) {
    return false;
  }
  const QJsonObject root = doc.object();
  language_name_ = root.value(QStringLiteral("name")).toString().trimmed();
  const QJsonObject strings =
      root.contains(QStringLiteral("strings")) &&
              root.value(QStringLiteral("strings")).isObject()
          ? root.value(QStringLiteral("strings")).toObject()
          : root;
  for (auto it = strings.constBegin(); it != strings.constEnd(); ++it) {
    if (it.key() == QLatin1StringView("name") ||
        it.key() == QLatin1StringView("code")) {
      continue;
    }
    if (it.value().isString()) {
      entries_.insert(it.key(), it.value().toString());
    }
  }
  return !entries_.isEmpty();
}

bool JsonTranslator::LoadFromFile(const QString& path) {
  QFile f(path);
  if (!f.open(QIODevice::ReadOnly)) {
    return false;
  }
  const QByteArray data = f.read(kMaxTranslationBytes + 1);
  if (data.size() > kMaxTranslationBytes) {
    return false;
  }
  return LoadFromJsonBytes(data);
}

QString JsonTranslator::translate(const char* /*context*/,
                                  const char* sourceText,
                                  const char* /*disambiguation*/,
                                  int /*n*/) const {
  if (!sourceText) {
    return {};
  }
  const QString key = QString::fromUtf8(sourceText);
  auto it = entries_.constFind(key);
  if (it != entries_.constEnd()) {
    return *it;
  }
  return {};
}

QList<LanguageOption> TranslationManager::AvailableLanguages() {
  QList<LanguageOption> out;
  out.append({QString(), QCoreApplication::translate("Launchy", "System (Auto)")});
  out.append({QStringLiteral("en"), QStringLiteral("English")});

  QSet<QString> seen = {QString(), QStringLiteral("en")};

  auto add_from_dir = [&](const QString& dir_path) {
    QDir dir(dir_path);
    if (!dir.exists()) return;
    const QFileInfoList files = dir.entryInfoList(
        {QStringLiteral("*.json")}, QDir::Files, QDir::Name);
    for (const QFileInfo& fi : files) {
      const QString code = fi.completeBaseName().trimmed();
      if (code.isEmpty() || seen.contains(code)) continue;
      JsonTranslator probe;
      if (!probe.LoadFromFile(fi.absoluteFilePath())) continue;
      seen.insert(code);
      const QString label = probe.language_name().isEmpty()
                                ? code
                                : probe.language_name();
      out.append({code, label});
    }
  };

  for (const QString& dir : ExternalTranslationDirs()) {
    add_from_dir(dir);
  }
  add_from_dir(QStringLiteral(":/translations"));
  return out;
}

void TranslationManager::ApplyLanguage(const QString& language_code) {
  auto& active = ActiveTranslatorStorage();
  if (active && QCoreApplication::instance()) {
    QCoreApplication::removeTranslator(active.get());
  }
  active.reset();

  const QString effective = ResolveEffectiveCode(language_code);
  ActiveCodeStorage() = effective;

  const QString path = FindTranslationFile(effective);
  if (path.isEmpty()) {
    return;
  }

  auto translator = std::make_unique<JsonTranslator>();
  if (translator->LoadFromFile(path) && QCoreApplication::instance()) {
    QCoreApplication::installTranslator(translator.get());
    active = std::move(translator);
  }
}

QString TranslationManager::ActiveLanguageCode() {
  return ActiveCodeStorage();
}

}  // namespace launchy
