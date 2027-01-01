#include "core/quicklinks.h"

#include <gtest/gtest.h>

namespace launchy {
namespace {

TEST(QuicklinksTest, DefaultQuicklinksAllAcceptQueryParamsAndIncludeAiMode) {
  const QList<Quicklink> defaults = DefaultQuicklinks();
  EXPECT_EQ(defaults.size(), 11);

  for (const auto& link : defaults) {
    EXPECT_TRUE(link.url_template.contains("{query}"))
        << link.keyword.toStdString();
    EXPECT_TRUE(IsAllowedWebUrl(link.url_template))
        << link.keyword.toStdString();
  }

  auto find_kw = [&](const QString& kw) -> const Quicklink* {
    for (const auto& link : defaults) {
      if (link.keyword == kw) return &link;
    }
    return nullptr;
  };

  const Quicklink* google = find_kw("g");
  ASSERT_NE(google, nullptr);
  EXPECT_EQ(google->id, "quicklink:google");

  const Quicklink* ai_mode = find_kw("ai");
  ASSERT_NE(ai_mode, nullptr);
  EXPECT_EQ(ai_mode->id, "quicklink:ai_mode");
  EXPECT_EQ(ai_mode->url_template,
            "https://www.google.com/search?udm=50&q={query}");

  const Quicklink* gpt = find_kw("gpt");
  ASSERT_NE(gpt, nullptr);
  EXPECT_EQ(gpt->id, "quicklink:chatgpt");
  EXPECT_EQ(gpt->url_template, "https://chatgpt.com/?q={query}");

  const Quicklink* claude = find_kw("claude");
  ASSERT_NE(claude, nullptr);
  EXPECT_EQ(claude->id, "quicklink:claude");
  EXPECT_EQ(claude->url_template, "https://claude.ai/new?q={query}");

  const Quicklink* pplx = find_kw("pplx");
  ASSERT_NE(pplx, nullptr);
  EXPECT_EQ(pplx->id, "quicklink:perplexity");
  EXPECT_EQ(pplx->url_template, "https://www.perplexity.ai/search?q={query}");

  EXPECT_NE(find_kw("maps"), nullptr);
  EXPECT_NE(find_kw("yt"), nullptr);
  EXPECT_NE(find_kw("w"), nullptr);
  EXPECT_NE(find_kw("r"), nullptr);
  EXPECT_NE(find_kw("tr"), nullptr);
  EXPECT_NE(find_kw("ddg"), nullptr);

  EXPECT_EQ(find_kw("gem"), nullptr);
  EXPECT_EQ(find_kw("gh"), nullptr);
  EXPECT_EQ(find_kw("cr"), nullptr);
  EXPECT_EQ(find_kw("cpp"), nullptr);
  EXPECT_EQ(find_kw("qt"), nullptr);
  EXPECT_EQ(find_kw("mdn"), nullptr);
}

TEST(QuicklinksTest, UrlEncodeUsesPlusForSpaces) {
  EXPECT_EQ(UrlEncode(u"hello world&more=1"), "hello+world%26more%3D1");
}

TEST(QuicklinksTest,
     BuildQuicklinkUrlHandlesQueryPathMultipleAndNoPlaceholder) {
  Quicklink query_link{"q", "Search", "s",
                       "https://www.google.com/search?q={query}", ""};
  EXPECT_EQ(BuildQuicklinkUrl(query_link, u"hello world"),
            "https://www.google.com/search?q=hello+world");

  Quicklink path_link{"m", "Maps", "maps",
                      "https://www.google.com/maps/search/{query}", ""};
  EXPECT_EQ(BuildQuicklinkUrl(path_link, u"coffee shop"),
            "https://www.google.com/maps/search/coffee%20shop");

  Quicklink multi_link{"x", "Multi", "x",
                       "https://example.com/{query}?q={query}&tag={query}", ""};
  EXPECT_EQ(BuildQuicklinkUrl(multi_link, u"a b"),
            "https://example.com/a%20b?q=a+b&tag=a+b");

  Quicklink no_placeholder{"gem", "Gemini", "gem",
                           "https://gemini.google.com/app", ""};
  EXPECT_EQ(BuildQuicklinkUrl(no_placeholder, u"explain epoll"),
            "https://gemini.google.com/app");
}

TEST(QuicklinksTest, NormalizeDirectUrlAndIsAllowedWebUrl) {
  EXPECT_EQ(NormalizeDirectUrl(u"example.com"), "https://example.com");
  EXPECT_EQ(NormalizeDirectUrl(u"docs.qt.io"), "https://docs.qt.io");
  EXPECT_EQ(NormalizeDirectUrl(u"example.com/path"),
            "https://example.com/path");
  EXPECT_EQ(NormalizeDirectUrl(u"www.example.com"), "https://www.example.com");
  EXPECT_EQ(NormalizeDirectUrl(u"https://launchy.net"),
            "https://launchy.net");
  EXPECT_EQ(NormalizeDirectUrl(u"http://localhost:8080"),
            "http://localhost:8080");
  EXPECT_FALSE(NormalizeDirectUrl(u"hello world").has_value());

  // Common local file extensions must not promote schemeless domains unless
  // scheme, www., or /path is present.
  EXPECT_FALSE(NormalizeDirectUrl(u"notes.md").has_value());
  EXPECT_FALSE(NormalizeDirectUrl(u"archive.zip").has_value());
  EXPECT_FALSE(NormalizeDirectUrl(u"main.cc").has_value());
  EXPECT_FALSE(NormalizeDirectUrl(u"script.sh").has_value());
  EXPECT_FALSE(NormalizeDirectUrl(u"config.json").has_value());
  EXPECT_FALSE(NormalizeDirectUrl(u"movie.mov").has_value());
  EXPECT_EQ(NormalizeDirectUrl(u"notes.md/view"), "https://notes.md/view");
  EXPECT_EQ(NormalizeDirectUrl(u"www.notes.md"), "https://www.notes.md");

  // Invalid domain labels and control chars/whitespace rejected.
  EXPECT_FALSE(NormalizeDirectUrl(u"example..com").has_value());
  EXPECT_FALSE(NormalizeDirectUrl(u".example.com").has_value());
  EXPECT_FALSE(NormalizeDirectUrl(u"example.com.").has_value());
  EXPECT_FALSE(NormalizeDirectUrl(u"-bad.com").has_value());
  EXPECT_FALSE(NormalizeDirectUrl(u"bad-.com").has_value());
  EXPECT_FALSE(NormalizeDirectUrl(u"foo\x01.com").has_value());
  EXPECT_FALSE(NormalizeDirectUrl(u"foo\n.com").has_value());

  EXPECT_TRUE(IsAllowedWebUrl(u"https://www.google.com/search?q={query}"));
  EXPECT_TRUE(IsAllowedWebUrl(u"http://example.com/test"));
  EXPECT_FALSE(IsAllowedWebUrl(u"javascript:alert(1)"));
  EXPECT_FALSE(IsAllowedWebUrl(u"file:///etc/passwd"));
  EXPECT_FALSE(IsAllowedWebUrl(u"data:text/html,<h1>x</h1>"));
  EXPECT_FALSE(IsAllowedWebUrl(u"https://"));
  EXPECT_FALSE(IsAllowedWebUrl(u"not a url"));
  EXPECT_FALSE(IsAllowedWebUrl(u"https://example.com/a b"));
  EXPECT_FALSE(IsAllowedWebUrl(u"https://example.com/\x01"));
  EXPECT_FALSE(IsAllowedWebUrl(u"https://example.com/\x7f"));
  EXPECT_FALSE(IsAllowedWebUrl(u"https://{query}.example.com/"));
  EXPECT_FALSE(IsAllowedWebUrl(u"https://user:{query}@example.com/"));
  EXPECT_FALSE(IsAllowedWebUrl(u"{query}://example.com/"));

  // Double quotes in quicklink URL templates are percent-encoded as %22 (#18).
  const QString sanitized = SanitizeQuicklinkUrlTemplate(
      u"https://www.google.com/search?q=\"{query}\"");
  EXPECT_EQ(sanitized, "https://www.google.com/search?q=%22{query}%22");
  EXPECT_TRUE(IsAllowedWebUrl(sanitized));
  Quicklink quoted_link{"q:exact", "Exact", "ex", sanitized, ""};
  EXPECT_EQ(BuildQuicklinkUrl(quoted_link, u"hello world"),
            "https://www.google.com/search?q=%22hello+world%22");
}

}  // namespace
}  // namespace launchy
