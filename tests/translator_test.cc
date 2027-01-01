#include "app/translator.h"

#include <gtest/gtest.h>

#include <QCoreApplication>

namespace launchy {
namespace {

TEST(TranslatorTest, LoadsJsonEntriesAndTranslates) {
  JsonTranslator tr;
  const QByteArray json = R"JSON({
    "code": "ja",
    "name": "日本語 (Japanese)",
    "strings": {
      "General": "一般",
      "About": "バージョン情報"
    }
  })JSON";
  ASSERT_TRUE(tr.LoadFromJsonBytes(json));
  EXPECT_EQ(tr.language_name(), QStringLiteral("日本語 (Japanese)"));
  EXPECT_EQ(tr.translate("SettingsDialog", "General"), QStringLiteral("一般"));
  EXPECT_EQ(tr.translate("SettingsDialog", "About"),
            QStringLiteral("バージョン情報"));
  EXPECT_TRUE(tr.translate("SettingsDialog", "Untranslated").isEmpty());
}

TEST(TranslatorTest, RejectsInvalidJson) {
  JsonTranslator tr;
  EXPECT_FALSE(tr.LoadFromJsonBytes("{ invalid"));
  EXPECT_TRUE(tr.isEmpty());
}

TEST(TranslatorTest, AvailableLanguagesIncludesSystemAndEnglish) {
  const QList<LanguageOption> langs = TranslationManager::AvailableLanguages();
  ASSERT_GE(langs.size(), 2);
  EXPECT_TRUE(langs[0].code.isEmpty());
  EXPECT_EQ(langs[1].code, QStringLiteral("en"));
}

}  // namespace
}  // namespace launchy
