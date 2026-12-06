#include "core/emoji_catalog.h"

#include <algorithm>
#include <array>
#include <iterator>
#include <optional>

#include "core/fuzzy_matcher.h"

namespace launchy {
namespace {

struct EmojiEntry {
  const char* glyph;
  const char* id;
  const char* name;
  const char* keywords;
  const char* codepoint;
};

constexpr EmojiEntry kEmojiEntries[] = {
    // Reactions & Smileys
    {"🔥", "1f525", "Fire", "fire flame hot lit burn", "U+1F525"},
    {"👍", "1f44d", "Thumbs Up", "thumbs up yes ok approve like +1", "U+1F44D"},
    {"👎", "1f44e", "Thumbs Down", "thumbs down no dislike -1", "U+1F44E"},
    {"❤️", "2764", "Red Heart", "heart love red like", "U+2764"},
    {"🚀", "1f680", "Rocket", "rocket launch ship fast space", "U+1F680"},
    {"✨", "2728", "Sparkles", "sparkles magic stars shine clean new",
     "U+2728"},
    {"🎉", "1f389", "Party Popper", "tada party celebrate congrats", "U+1F389"},
    {"😂", "1f602", "Tears of Joy", "laugh lol joy haha funny cry", "U+1F602"},
    {"🤣", "1f923", "ROFL", "rofl laugh floor haha lol", "U+1F923"},
    {"😊", "1f60a", "Smiling Face", "smile happy blush warm", "U+1F60A"},
    {"😁", "1f601", "Grinning Face", "grin happy smile teeth", "U+1F601"},
    {"😉", "1f609", "Winking Face", "wink flirt joke", "U+1F609"},
    {"😍", "1f60d", "Heart Eyes", "love heart eyes adore", "U+1F60D"},
    {"🥳", "1f973", "Partying Face", "party celebrate birthday hat", "U+1F973"},
    {"🤔", "1f914", "Thinking Face", "think hmm wonder question", "U+1F914"},
    {"🤨", "1f928", "Raised Eyebrow", "skeptic suspect doubt eyebrow",
     "U+1F928"},
    {"😐", "1f610", "Neutral Face", "neutral meh poker face", "U+1F610"},
    {"🙄", "1f644", "Rolling Eyes", "eyeroll whatever annoyed", "U+1F644"},
    {"😅", "1f605", "Grinning Sweat", "sweat nervous phew awkward", "U+1F605"},
    {"😬", "1f62c", "Grimacing Face", "grimace awkward yikes oops", "U+1F62C"},
    {"😎", "1f60e", "Sunglasses", "cool shades awesome", "U+1F60E"},
    {"🤯", "1f92f", "Mind Blown", "mind blown shocked explode wow", "U+1F92F"},
    {"😭", "1f62d", "Loudly Crying", "cry sob sad tears", "U+1F62D"},
    {"😢", "1f622", "Crying Face", "sad tear cry", "U+1F622"},
    {"😤", "1f624", "Steam From Nose", "triumph hmph frustrated", "U+1F624"},
    {"😡", "1f621", "Angry Face", "angry mad rage red", "U+1F621"},
    {"🥺", "1f97a", "Pleading Face", "pleading puppy eyes please", "U+1F97A"},
    {"😴", "1f634", "Sleeping Face", "sleep zzz tired nap", "U+1F634"},
    {"🫠", "1fae0", "Melting Face", "melt hot awkward", "U+1FAE0"},
    {"🫡", "1fae1", "Saluting Face", "salute sir aye yes", "U+1FAE1"},
    {"🫣", "1fae3", "Peeking Eye", "peek shy nervous look", "U+1FAE3"},
    {"🥹", "1f979", "Holding Back Tears", "touched emotional grateful",
     "U+1F979"},
    {"😇", "1f607", "Halo Face", "angel innocent halo", "U+1F607"},
    {"🤪", "1f92a", "Zany Face", "zany crazy silly goofy", "U+1F92A"},
    {"🤗", "1f917", "Hugging Face", "hug warm embrace", "U+1F917"},
    {"🤫", "1f92b", "Shushing Face", "shh quiet secret hush", "U+1F92B"},
    {"🙃", "1f643", "Upside-Down Face", "upside down sarcasm smile", "U+1F643"},

    // Hands & People
    {"👏", "1f44f", "Clapping Hands", "clap bravo applause", "U+1F44F"},
    {"🙏", "1f64f", "Folded Hands", "pray thanks please highfive", "U+1F64F"},
    {"🙌", "1f64c", "Raising Hands", "hooray yay hands celebrate", "U+1F64C"},
    {"🤝", "1f91d", "Handshake", "handshake deal agree", "U+1F91D"},
    {"👋", "1f44b", "Waving Hand", "wave hello hi bye", "U+1F44B"},
    {"✌️", "270c", "Victory Hand", "peace victory two", "U+270C"},
    {"🤞", "1f91e", "Crossed Fingers", "luck fingers crossed hope", "U+1F91E"},
    {"💪", "1f4aa", "Flexed Biceps", "strong muscle flex power gym", "U+1F4AA"},
    {"👀", "1f440", "Eyes", "eyes look watch see review", "U+1F440"},
    {"🤦", "1f926", "Facepalm", "facepalm doh smh", "U+1F926"},
    {"🤷", "1f937", "Person Shrugging", "shrug dunno idk", "U+1F937"},
    {"¯\\_(ツ)_/¯", "shrug_kaomoji", "Shrug Kaomoji", "shrug kaomoji idk",
     "Kaomoji"},
    {"(╯°□°)╯︵ ┻━┻", "tableflip", "Table Flip", "tableflip rage flip",
     "Kaomoji"},
    {"🫡", "1fae1_salute", "Salute", "respect salute aye", "U+1FAE1"},

    // Hearts
    {"🧡", "1f9e1", "Orange Heart", "orange heart", "U+1F9E1"},
    {"💛", "1f49b", "Yellow Heart", "yellow heart", "U+1F49B"},
    {"💚", "1f49a", "Green Heart", "green heart", "U+1F49A"},
    {"💙", "1f499", "Blue Heart", "blue heart", "U+1F499"},
    {"💜", "1f49c", "Purple Heart", "purple heart", "U+1F49C"},
    {"🤍", "1f90d", "White Heart", "white heart", "U+1F90D"},
    {"💔", "1f494", "Broken Heart", "broken heart sad", "U+1F494"},

    // Status, Marks & Alerts
    {"✅", "2705", "Check Mark Button", "check done yes pass ok", "U+2705"},
    {"❌", "274c", "Cross Mark", "cross x no fail wrong delete", "U+274C"},
    {"⚠️", "26a0", "Warning", "warn warning alert caution", "U+26A0"},
    {"🚨", "1f6a8", "Rotating Light", "alarm siren urgent alert", "U+1F6A8"},
    {"ℹ️", "2139", "Information", "info information help", "U+2139"},
    {"❓", "2753", "Question Mark", "question help why", "U+2753"},
    {"❗", "2757", "Exclamation Mark", "bang alert important", "U+2757"},
    {"💯", "1f4af", "Hundred Points", "100 hundred perfect score", "U+1F4AF"},
    {"⭐", "2b50", "Star", "star favorite rating", "U+2B50"},
    {"🌟", "1f31f", "Glowing Star", "star glow awesome", "U+1F31F"},
    {"⚡", "26a1", "High Voltage", "lightning zap fast bolt power", "U+26A1"},
    {"💥", "1f4a5", "Collision", "boom bang explosion", "U+1F4A5"},
    {"🟢", "1f7e2", "Green Circle", "green online go pass circle", "U+1F7E2"},
    {"🟡", "1f7e1", "Yellow Circle", "yellow pending warn circle", "U+1F7E1"},
    {"🔴", "1f534", "Red Circle", "red stop fail live record circle",
     "U+1F534"},
    {"🔵", "1f535", "Blue Circle", "blue circle", "U+1F535"},
    {"⭕", "2b55", "Hollow Red Circle", "circle ring o", "U+2B55"},

    // Work, Tech & Objects
    {"💻", "1f4bb", "Laptop", "laptop computer code pc mac", "U+1F4BB"},
    {"🖥️", "1f5a5", "Desktop Computer", "desktop monitor screen pc", "U+1F5A5"},
    {"⌨️", "2328", "Keyboard", "keyboard type keys", "U+2328"},
    {"🐞", "1f41e", "Lady Beetle", "bug debug issue", "U+1F41E"},
    {"🐛", "1f41b", "Bug", "bug debug issue insect", "U+1F41B"},
    {"🔧", "1f527", "Wrench", "wrench tool fix settings", "U+1F527"},
    {"⚙️", "2699", "Gear", "gear settings config cog", "U+2699"},
    {"🔒", "1f512", "Locked", "lock private secure password", "U+1F512"},
    {"🔓", "1f513", "Unlocked", "unlock open security", "U+1F513"},
    {"🔑", "1f511", "Key", "key password secret auth", "U+1F511"},
    {"📌", "1f4cc", "Pushpin", "pin tack bookmark", "U+1F4CC"},
    {"📍", "1f4cd", "Round Pushpin", "location map pin", "U+1F4CD"},
    {"📝", "1f4dd", "Memo", "note memo write edit doc", "U+1F4DD"},
    {"📄", "1f4c4", "Page Facing Up", "file page doc document", "U+1F4C4"},
    {"📁", "1f4c1", "File Folder", "folder directory dir", "U+1F4C1"},
    {"📅", "1f4c5", "Calendar", "calendar date schedule event", "U+1F4C5"},
    {"⏰", "23f0", "Alarm Clock", "clock alarm timer time", "U+23F0"},
    {"⏳", "23f3", "Hourglass", "hourglass wait loading time", "U+23F3"},
    {"🔍", "1f50d", "Magnifying Glass", "search find zoom inspect", "U+1F50D"},
    {"💡", "1f4a1", "Light Bulb", "idea bulb tip bright", "U+1F4A1"},
    {"🎯", "1f3af", "Direct Hit", "target goal bullseye focus", "U+1F3AF"},
    {"🏆", "1f3c6", "Trophy", "trophy win winner award", "U+1F3C6"},
    {"🎵", "1f3b5", "Musical Note", "music note song audio", "U+1F3B5"},
    {"🎧", "1f3a7", "Headphone", "headphones music audio listen", "U+1F3A7"},
    {"📸", "1f4f8", "Camera With Flash", "camera photo snapshot", "U+1F4F8"},
    {"🔗", "1f517", "Link", "link url chain", "U+1F517"},
    {"📦", "1f4e6", "Package", "package box ship release", "U+1F4E6"},
    {"🗑️", "1f5d1", "Wastebasket", "trash delete bin remove", "U+1F5D1"},
    {"📧", "1f4e7", "E-Mail", "email mail message inbox", "U+1F4E7"},
    {"💬", "1f4ac", "Speech Balloon", "chat comment message bubble", "U+1F4AC"},
    {"🔔", "1f514", "Bell", "bell notify notification alert", "U+1F514"},
    {"🔇", "1f507", "Muted Speaker", "mute silent quiet", "U+1F507"},

    // Nature, Weather, Food & Drink
    {"☕", "2615", "Hot Beverage", "coffee tea espresso cafe mug", "U+2615"},
    {"🍵", "1f375", "Teacup", "tea matcha green", "U+1F375"},
    {"🍺", "1f37a", "Beer Mug", "beer cheers drink", "U+1F37A"},
    {"🍷", "1f377", "Wine Glass", "wine drink", "U+1F377"},
    {"🍕", "1f355", "Pizza", "pizza food slice", "U+1F355"},
    {"🍔", "1f354", "Hamburger", "burger food lunch", "U+1F354"},
    {"🌮", "1f32e", "Taco", "taco food", "U+1F32E"},
    {"🥑", "1f951", "Avocado", "avocado food", "U+1F951"},
    {"🍎", "1f34e", "Red Apple", "apple fruit", "U+1F34E"},
    {"☀️", "2600", "Sun", "sun sunny weather bright", "U+2600"},
    {"🌤️", "1f324", "Sun Behind Cloud", "weather partly cloudy", "U+1F324"},
    {"🌧️", "1f327", "Cloud With Rain", "rain weather wet", "U+1F327"},
    {"❄️", "2744", "Snowflake", "snow winter cold freeze", "U+2744"},
    {"🌈", "1f308", "Rainbow", "rainbow pride colors", "U+1F308"},
    {"🌍", "1f30d", "Globe Europe-Africa", "earth world globe planet",
     "U+1F30D"},
    {"🐶", "1f436", "Dog Face", "dog puppy pet", "U+1F436"},
    {"🐱", "1f431", "Cat Face", "cat kitty pet", "U+1F431"},
    {"🦄", "1f984", "Unicorn", "unicorn magic", "U+1F984"},

    // Symbols & Typography
    {"→", "sym_arrow_right", "Right Arrow", "arrow right -> next", "U+2192"},
    {"←", "sym_arrow_left", "Left Arrow", "arrow left <- prev back", "U+2190"},
    {"↑", "sym_arrow_up", "Up Arrow", "arrow up", "U+2191"},
    {"↓", "sym_arrow_down", "Down Arrow", "arrow down", "U+2193"},
    {"↔", "sym_arrow_lr", "Left Right Arrow", "arrow both <->", "U+2194"},
    {"⇒", "sym_dbl_arrow_right", "Rightwards Double Arrow", "implies => arrow",
     "U+21D2"},
    {"✓", "sym_check", "Check Mark", "check tick yes", "U+2713"},
    {"✗", "sym_cross", "Ballot X", "cross x no", "U+2717"},
    {"•", "sym_bullet", "Bullet", "bullet dot list", "U+2022"},
    {"—", "sym_em_dash", "Em Dash", "em dash -- punctuation", "U+2014"},
    {"–", "sym_en_dash", "En Dash", "en dash - range", "U+2013"},
    {"…", "sym_ellipsis", "Horizontal Ellipsis", "ellipsis ... dots", "U+2026"},
    {"°", "sym_degree", "Degree Sign", "degree temp angle", "U+00B0"},
    {"±", "sym_plus_minus", "Plus-Minus Sign", "plus minus +- math", "U+00B1"},
    {"×", "sym_mult", "Multiplication Sign", "times multiply x math", "U+00D7"},
    {"÷", "sym_div", "Division Sign", "divide math", "U+00F7"},
    {"≠", "sym_neq", "Not Equal To", "not equal != math", "U+2260"},
    {"≤", "sym_leq", "Less-Than or Equal To", "less equal <= math", "U+2264"},
    {"≥", "sym_geq", "Greater-Than or Equal To", "greater equal >= math",
     "U+2265"},
    {"≈", "sym_approx", "Almost Equal To", "approx almost ~ math", "U+2248"},
    {"∞", "sym_infinity", "Infinity", "infinity inf loop forever math",
     "U+221E"},
    {"©", "sym_copyright", "Copyright Sign", "copyright c legal", "U+00A9"},
    {"®", "sym_registered", "Registered Sign", "registered r legal", "U+00AE"},
    {"™", "sym_tm", "Trade Mark Sign", "trademark tm", "U+2122"},
    {"€", "sym_euro", "Euro Sign", "euro currency eur", "U+20AC"},
    {"£", "sym_pound", "Pound Sign", "pound gbp currency", "U+00A3"},
    {"¥", "sym_yen", "Yen Sign", "yen jpy cny currency", "U+00A5"},
    {"⌘", "sym_cmd", "Command Key", "command cmd mac super meta key", "U+2318"},
    {"⌥", "sym_opt", "Option Key", "option alt mac key", "U+2325"},
    {"⇧", "sym_shift", "Shift Key", "shift key", "U+21E7"},
    {"⌃", "sym_ctrl", "Control Key", "ctrl control key", "U+2303"},
};

SearchResult MakeEmojiResult(const EmojiEntry& e, int score,
                             QList<int> match_positions) {
  CatalogItem item;
  item.id = QString("emoji:%1").arg(QLatin1StringView(e.id));
  item.title = QString("%1  %2").arg(QString::fromUtf8(e.glyph),
                                     QString::fromUtf8(e.name));
  item.subtitle = QString("%1 · %2").arg(QString::fromUtf8(e.keywords),
                                         QString::fromUtf8(e.codepoint));
  item.keywords = QString::fromUtf8(e.keywords);
  item.target = QString::fromUtf8(e.glyph);
  item.copy_text = QString::fromUtf8(e.glyph);
  item.icon_name = QString("emoji:%1").arg(QString::fromUtf8(e.glyph));
  item.kind = ItemKind::kEmoji;
  item.actions = {{"copy_emoji", "Copy to Clipboard", "Enter", false}};
  return SearchResult{std::move(item), score, std::move(match_positions),
                      QStringLiteral("Emoji & Symbols")};
}

}  // namespace

bool IsEmojiQuery(QStringView query, QString* filter_out) {
  const QString trimmed = query.trimmed().toString();
  if (trimmed.isEmpty()) return false;

  if (trimmed.startsWith(u':')) {
    if (filter_out) {
      *filter_out = trimmed.mid(1).trimmed();
    }
    return true;
  }

  const QString lower = trimmed.toLower();
  static constexpr std::array<const char*, 4> kPrefixes = {"emoji", "symbol",
                                                           "sym", "em"};
  for (const char* p : kPrefixes) {
    const QLatin1StringView pv(p);
    if (lower == pv) {
      if (filter_out) filter_out->clear();
      return true;
    }
    if (lower.startsWith(pv) && lower.size() > pv.size() &&
        lower[pv.size()].isSpace()) {
      if (filter_out) {
        *filter_out = trimmed.mid(pv.size() + 1).trimmed();
      }
      return true;
    }
  }
  return false;
}

QList<SearchResult> SearchEmojiCatalog(QStringView query, int max_results) {
  QString filter;
  if (!IsEmojiQuery(query, &filter) || max_results <= 0) {
    return {};
  }

  QList<SearchResult> out;
  if (filter.isEmpty()) {
    const int limit =
        std::min<int>(max_results, static_cast<int>(std::size(kEmojiEntries)));
    out.reserve(limit);
    for (int i = 0; i < limit; ++i) {
      out.append(MakeEmojiResult(kEmojiEntries[i], 1000 - i, {}));
    }
    return out;
  }

  const QString lower_filter = filter.toLower();
  for (const EmojiEntry& e : kEmojiEntries) {
    const QString name = QString::fromUtf8(e.name);
    const QString kw = QString::fromUtf8(e.keywords);

    std::optional<int> best;
    QList<int> title_positions;
    auto update_best = [&](int candidate_score) {
      if (!best.has_value() || candidate_score > *best) {
        best = candidate_score;
      }
    };

    if (name.compare(filter, Qt::CaseInsensitive) == 0) {
      best = 400;
    } else if (auto m = FuzzyMatchString(filter, name)) {
      best = m->score + 20;
      const int offset = QString::fromUtf8(e.glyph).size() + 2;
      for (int pos : m->positions) {
        title_positions.append(pos + offset);
      }
    }

    const QStringList kw_tokens = kw.split(u' ', Qt::SkipEmptyParts);
    for (const QString& tok : kw_tokens) {
      if (tok == lower_filter) {
        update_best(340);
      } else if (tok.startsWith(lower_filter)) {
        update_best(280);
      }
    }
    if (auto km = FuzzyMatchString(filter, kw)) {
      update_best(km->score);
    }

    if (best.has_value()) {
      out.append(MakeEmojiResult(e, *best, std::move(title_positions)));
    }
  }

  std::stable_sort(out.begin(), out.end(),
                   [](const SearchResult& a, const SearchResult& b) {
                     if (a.score != b.score) return a.score > b.score;
                     return a.item.title < b.item.title;
                   });
  if (out.size() > max_results) {
    out.resize(max_results);
  }
  return out;
}

}  // namespace launchy
