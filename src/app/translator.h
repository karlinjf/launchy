#ifndef LAUNCHY_APP_TRANSLATOR_H_
#define LAUNCHY_APP_TRANSLATOR_H_

#include <QHash>
#include <QList>
#include <QString>
#include <QTranslator>

namespace launchy {

struct LanguageOption {
  QString code;          // "" for System, "en", "ja", etc.
  QString display_name;  // e.g. "System (Auto)", "English", "日本語 (Japanese)"
};

class JsonTranslator : public QTranslator {
  Q_OBJECT

 public:
  explicit JsonTranslator(QObject* parent = nullptr);

  bool LoadFromJsonBytes(const QByteArray& data);
  bool LoadFromFile(const QString& path);

  QString language_name() const { return language_name_; }
  bool isEmpty() const override { return entries_.isEmpty(); }
  QString translate(const char* context, const char* sourceText,
                    const char* disambiguation = nullptr,
                    int n = -1) const override;

 private:
  QString language_name_;
  QHash<QString, QString> entries_;
};

class TranslationManager {
 public:
  // Returns System (Auto), English, built-in languages, and any external
  // translations/*.json files found in the user data or application directory.
  static QList<LanguageOption> AvailableLanguages();

  // Resolves ""/"system" against QLocale::system() and installs or removes the
  // active QTranslator on QCoreApplication::instance().
  static void ApplyLanguage(const QString& language_code);

  // Active resolved language code (e.g. "en", "ja").
  static QString ActiveLanguageCode();
};

}  // namespace launchy

#endif  // LAUNCHY_APP_TRANSLATOR_H_
