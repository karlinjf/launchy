#include "core/time_date.h"

#include <QDate>
#include <QDateTime>
#include <QHash>
#include <QLocale>
#include <QRegularExpression>
#include <QTime>
#include <QTimeZone>
#include <array>
#include <cstdlib>

namespace launchy {
namespace {

struct ZoneAlias {
  const char* key;
  const char* iana_id;
  int fixed_offset_secs;  // Used only when iana_id == nullptr.
  const char* label;
};

struct RegionEntry {
  const char* key;
  const char* iana_id;
  const char* display_label;
  const char* suffix_label;
  bool allow_standalone;
  bool allow_unknown_city_fallback;
  QLocale::Territory territory = QLocale::AnyTerritory;
};

struct CityEntry {
  const char* key;
  const char* iana_id;
  const char* label;
};

constexpr int kNoFixed = 0;

constexpr ZoneAlias kFixedAndZoneAliases[] = {
    // Standard / fixed abbreviations & generic US/EU/world zones
    {"utc", "UTC", kNoFixed, "UTC"},
    {"gmt", "UTC", kNoFixed, "GMT"},
    {"z", "UTC", kNoFixed, "UTC"},
    {"et", "America/New_York", kNoFixed, "Eastern Time"},
    {"eastern", "America/New_York", kNoFixed, "Eastern Time"},
    {"est", nullptr, -5 * 3600, "EST (UTC-5)"},
    {"edt", nullptr, -4 * 3600, "EDT (UTC-4)"},
    {"ct", "America/Chicago", kNoFixed, "Central Time"},
    {"central", "America/Chicago", kNoFixed, "Central Time"},
    {"cst", nullptr, -6 * 3600, "CST (UTC-6)"},
    {"cdt", nullptr, -5 * 3600, "CDT (UTC-5)"},
    {"mt", "America/Denver", kNoFixed, "Mountain Time"},
    {"mountain", "America/Denver", kNoFixed, "Mountain Time"},
    {"mst", nullptr, -7 * 3600, "MST (UTC-7)"},
    {"mdt", nullptr, -6 * 3600, "MDT (UTC-6)"},
    {"pt", "America/Los_Angeles", kNoFixed, "Pacific Time"},
    {"pacific", "America/Los_Angeles", kNoFixed, "Pacific Time"},
    {"pst", nullptr, -8 * 3600, "PST (UTC-8)"},
    {"pdt", nullptr, -7 * 3600, "PDT (UTC-7)"},
    {"akt", "America/Anchorage", kNoFixed, "Alaska Time"},
    {"akst", nullptr, -9 * 3600, "AKST (UTC-9)"},
    {"akdt", nullptr, -8 * 3600, "AKDT (UTC-8)"},
    {"hst", nullptr, -10 * 3600, "HST (UTC-10)"},
    {"ast", nullptr, -4 * 3600, "AST (UTC-4)"},
    {"adt", nullptr, -3 * 3600, "ADT (UTC-3)"},
    {"nst", nullptr, -3 * 3600 - 1800, "NST (UTC-3:30)"},
    {"ndt", nullptr, -2 * 3600 - 1800, "NDT (UTC-2:30)"},
    {"wet", nullptr, 0, "WET (UTC+0)"},
    {"west", nullptr, 1 * 3600, "WEST (UTC+1)"},
    {"bst", nullptr, 1 * 3600, "BST (UTC+1)"},
    {"cet", nullptr, 1 * 3600, "CET (UTC+1)"},
    {"cest", nullptr, 2 * 3600, "CEST (UTC+2)"},
    {"eet", nullptr, 2 * 3600, "EET (UTC+2)"},
    {"eest", nullptr, 3 * 3600, "EEST (UTC+3)"},
    {"msk", "Europe/Moscow", kNoFixed, "MSK (Moscow)"},
    {"trt", "Europe/Istanbul", kNoFixed, "TRT (Turkey)"},
    {"gst", "Asia/Dubai", kNoFixed, "GST (Gulf)"},
    {"pkt", "Asia/Karachi", kNoFixed, "PKT (Pakistan)"},
    {"ist", "Asia/Kolkata", kNoFixed, "IST (India)"},
    {"bdt", "Asia/Dhaka", kNoFixed, "BDT (Bangladesh)"},
    {"ict", "Asia/Bangkok", kNoFixed, "ICT (Indochina)"},
    {"wib", "Asia/Jakarta", kNoFixed, "WIB (Western Indonesia)"},
    {"sgt", "Asia/Singapore", kNoFixed, "SGT (Singapore)"},
    {"hkt", "Asia/Hong_Kong", kNoFixed, "HKT (Hong Kong)"},
    {"pht", "Asia/Manila", kNoFixed, "PHT (Philippines)"},
    {"jst", "Asia/Tokyo", kNoFixed, "JST (Japan)"},
    {"kst", "Asia/Seoul", kNoFixed, "KST (Korea)"},
    {"awst", nullptr, 8 * 3600, "AWST (UTC+8)"},
    {"acst", nullptr, 9 * 3600 + 1800, "ACST (UTC+9:30)"},
    {"acdt", nullptr, 10 * 3600 + 1800, "ACDT (UTC+10:30)"},
    {"aest", nullptr, 10 * 3600, "AEST (UTC+10)"},
    {"aedt", nullptr, 11 * 3600, "AEDT (UTC+11)"},
    {"nzst", nullptr, 12 * 3600, "NZST (UTC+12)"},
    {"nzdt", nullptr, 13 * 3600, "NZDT (UTC+13)"},
    {"brt", "America/Sao_Paulo", kNoFixed, "BRT (Brasília)"},
    {"art", "America/Argentina/Buenos_Aires", kNoFixed, "ART (Argentina)"},
    {"sast", "Africa/Johannesburg", kNoFixed, "SAST (South Africa)"},
    {"eat", "Africa/Nairobi", kNoFixed, "EAT (East Africa)"},
    {"cat", nullptr, 2 * 3600, "CAT (UTC+2)"},
    {"wat", nullptr, 1 * 3600, "WAT (UTC+1)"},
};

// Specific <city> <region> overrides (split-timezone states & disambiguation).
constexpr CityEntry kCityRegionOverrides[] = {
    {"el paso tx", "America/Denver", "El Paso, TX"},
    {"el paso texas", "America/Denver", "El Paso, TX"},
    {"pensacola fl", "America/Chicago", "Pensacola, FL"},
    {"pensacola florida", "America/Chicago", "Pensacola, FL"},
    {"panama city fl", "America/Chicago", "Panama City, FL"},
    {"panama city florida", "America/Chicago", "Panama City, FL"},
    {"knoxville tn", "America/New_York", "Knoxville, TN"},
    {"knoxville tennessee", "America/New_York", "Knoxville, TN"},
    {"chattanooga tn", "America/New_York", "Chattanooga, TN"},
    {"chattanooga tennessee", "America/New_York", "Chattanooga, TN"},
    {"nashville tn", "America/Chicago", "Nashville, TN"},
    {"nashville tennessee", "America/Chicago", "Nashville, TN"},
    {"memphis tn", "America/Chicago", "Memphis, TN"},
    {"memphis tennessee", "America/Chicago", "Memphis, TN"},
    {"bowling green ky", "America/Chicago", "Bowling Green, KY"},
    {"bowling green kentucky", "America/Chicago", "Bowling Green, KY"},
    {"owensboro ky", "America/Chicago", "Owensboro, KY"},
    {"owensboro kentucky", "America/Chicago", "Owensboro, KY"},
    {"paducah ky", "America/Chicago", "Paducah, KY"},
    {"paducah kentucky", "America/Chicago", "Paducah, KY"},
    {"evansville in", "America/Chicago", "Evansville, IN"},
    {"evansville indiana", "America/Chicago", "Evansville, IN"},
    {"gary in", "America/Chicago", "Gary, IN"},
    {"gary indiana", "America/Chicago", "Gary, IN"},
    {"rapid city sd", "America/Denver", "Rapid City, SD"},
    {"rapid city south dakota", "America/Denver", "Rapid City, SD"},
    {"coeur dalene id", "America/Los_Angeles", "Coeur d'Alene, ID"},
    {"coeur dalene idaho", "America/Los_Angeles", "Coeur d'Alene, ID"},
    {"coeur d alene id", "America/Los_Angeles", "Coeur d'Alene, ID"},
    {"coeur d alene idaho", "America/Los_Angeles", "Coeur d'Alene, ID"},
    {"ontario or", "America/Denver", "Ontario, OR"},
    {"ontario oregon", "America/Denver", "Ontario, OR"},
    {"portland me", "America/New_York", "Portland, ME"},
    {"portland maine", "America/New_York", "Portland, ME"},
    {"portland or", "America/Los_Angeles", "Portland, OR"},
    {"portland oregon", "America/Los_Angeles", "Portland, OR"},
    {"vancouver wa", "America/Los_Angeles", "Vancouver, WA"},
    {"vancouver washington", "America/Los_Angeles", "Vancouver, WA"},
    {"vancouver bc", "America/Vancouver", "Vancouver, BC"},
    {"vancouver british columbia", "America/Vancouver", "Vancouver, BC"},
    {"vancouver ca", "America/Vancouver", "Vancouver, Canada"},
    {"vancouver canada", "America/Vancouver", "Vancouver, Canada"},
    {"london on", "America/Toronto", "London, ON"},
    {"london ontario", "America/Toronto", "London, ON"},
    {"london canada", "America/Toronto", "London, Canada"},
    {"london uk", "Europe/London", "London, UK"},
    {"london england", "Europe/London", "London, UK"},
    {"toronto ca", "America/Toronto", "Toronto, Canada"},
    {"montreal ca", "America/Toronto", "Montreal, Canada"},
    {"calgary ca", "America/Edmonton", "Calgary, Canada"},
    {"edmonton ca", "America/Edmonton", "Edmonton, Canada"},
    {"ottawa ca", "America/Toronto", "Ottawa, Canada"},
    {"winnipeg ca", "America/Winnipeg", "Winnipeg, Canada"},
    {"halifax ca", "America/Halifax", "Halifax, Canada"},
    {"victoria ca", "America/Vancouver", "Victoria, Canada"},
    {"hamilton ca", "America/Toronto", "Hamilton, Canada"},
    {"quebec ca", "America/Toronto", "Quebec, Canada"},
    {"quebec city ca", "America/Toronto", "Quebec City, Canada"},
    {"saskatoon ca", "America/Regina", "Saskatoon, Canada"},
    {"regina ca", "America/Regina", "Regina, Canada"},
    {"st johns ca", "America/St_Johns", "St. John's, Canada"},
    {"cambridge ma", "America/New_York", "Cambridge, MA"},
    {"cambridge massachusetts", "America/New_York", "Cambridge, MA"},
    {"cambridge uk", "Europe/London", "Cambridge, UK"},
    {"cambridge england", "Europe/London", "Cambridge, UK"},
    {"san jose ca", "America/Los_Angeles", "San Jose, CA"},
    {"san jose california", "America/Los_Angeles", "San Jose, CA"},
    {"san jose cr", "America/Costa_Rica", "San Jose, Costa Rica"},
    {"san jose costa rica", "America/Costa_Rica", "San Jose, Costa Rica"},
    {"las vegas nv", "America/Los_Angeles", "Las Vegas, NV"},
    {"las vegas nevada", "America/Los_Angeles", "Las Vegas, NV"},
    {"las vegas nm", "America/Denver", "Las Vegas, NM"},
    {"las vegas new mexico", "America/Denver", "Las Vegas, NM"},
    {"fayetteville ar", "America/Chicago", "Fayetteville, AR"},
    {"fayetteville arkansas", "America/Chicago", "Fayetteville, AR"},
    {"fayetteville nc", "America/New_York", "Fayetteville, NC"},
    {"fayetteville north carolina", "America/New_York", "Fayetteville, NC"},
    {"columbus oh", "America/New_York", "Columbus, OH"},
    {"columbus ohio", "America/New_York", "Columbus, OH"},
    {"columbus ga", "America/New_York", "Columbus, GA"},
    {"columbus georgia", "America/New_York", "Columbus, GA"},
    {"springfield il", "America/Chicago", "Springfield, IL"},
    {"springfield illinois", "America/Chicago", "Springfield, IL"},
    {"springfield mo", "America/Chicago", "Springfield, MO"},
    {"springfield missouri", "America/Chicago", "Springfield, MO"},
    {"springfield ma", "America/New_York", "Springfield, MA"},
    {"springfield massachusetts", "America/New_York", "Springfield, MA"},
    {"kansas city mo", "America/Chicago", "Kansas City, MO"},
    {"kansas city missouri", "America/Chicago", "Kansas City, MO"},
    {"kansas city ks", "America/Chicago", "Kansas City, KS"},
    {"kansas city kansas", "America/Chicago", "Kansas City, KS"},
    {"charleston sc", "America/New_York", "Charleston, SC"},
    {"charleston south carolina", "America/New_York", "Charleston, SC"},
    {"charleston wv", "America/New_York", "Charleston, WV"},
    {"charleston west virginia", "America/New_York", "Charleston, WV"},
    {"alexandria va", "America/New_York", "Alexandria, VA"},
    {"alexandria virginia", "America/New_York", "Alexandria, VA"},
    {"alexandria la", "America/Chicago", "Alexandria, LA"},
    {"alexandria louisiana", "America/Chicago", "Alexandria, LA"},
    {"alexandria egypt", "Africa/Cairo", "Alexandria, Egypt"},
    {"birmingham al", "America/Chicago", "Birmingham, AL"},
    {"birmingham alabama", "America/Chicago", "Birmingham, AL"},
    {"birmingham uk", "Europe/London", "Birmingham, UK"},
    {"birmingham england", "Europe/London", "Birmingham, UK"},
    {"marquette mi", "America/Detroit", "Marquette, MI"},
    {"menominee mi", "America/Chicago", "Menominee, MI"},
    {"st george ut", "America/Denver", "St. George, UT"},
    {"santa fe nm", "America/Denver", "Santa Fe, NM"},
    {"lima pe", "America/Lima", "Lima, Peru"},
    {"charlottetown pe", "America/Halifax", "Charlottetown, PE"},
    {"berlin de", "Europe/Berlin", "Berlin, Germany"},
};

constexpr RegionEntry kRegions[] = {
    // US States + DC + Puerto Rico (full name & 2-letter postal code)
    {"alabama", "America/Chicago", "Alabama", "AL", true, true},
    {"al", "America/Chicago", "Alabama", "AL", false, true},
    {"alaska", "America/Anchorage", "Alaska", "AK", true, true},
    {"ak", "America/Anchorage", "Alaska", "AK", true, true},
    {"arizona", "America/Phoenix", "Arizona", "AZ", true, true},
    {"az", "America/Phoenix", "Arizona", "AZ", true, true},
    {"arkansas", "America/Chicago", "Arkansas", "AR", true, true},
    {"ar", "America/Chicago", "Arkansas", "AR", true, true},
    {"california", "America/Los_Angeles", "California", "CA", true, true},
    {"ca", "America/Los_Angeles", "California", "CA", true, true},
    {"colorado", "America/Denver", "Colorado", "CO", true, true},
    {"co", "America/Denver", "Colorado", "CO", true, true},
    {"connecticut", "America/New_York", "Connecticut", "CT", true, true},
    {"ct", "America/New_York", "Connecticut", "CT", true, true},
    {"delaware", "America/New_York", "Delaware", "DE", true, true},
    {"de", "America/New_York", "Delaware", "DE", false, true},
    {"district of columbia", "America/New_York", "Washington, DC", "DC", true,
     true},
    {"dc", "America/New_York", "Washington, DC", "DC", true, true},
    {"florida", "America/New_York", "Florida", "FL", true, true},
    {"fl", "America/New_York", "Florida", "FL", true, true},
    {"georgia", "America/New_York", "Georgia", "GA", true, true},
    {"ga", "America/New_York", "Georgia", "GA", true, true},
    {"hawaii", "Pacific/Honolulu", "Hawaii", "HI", true, true},
    {"hi", "Pacific/Honolulu", "Hawaii", "HI", false, true},
    {"idaho", "America/Denver", "Idaho", "ID", true, true},
    {"id", "America/Denver", "Idaho", "ID", false, true},
    {"illinois", "America/Chicago", "Illinois", "IL", true, true},
    {"il", "America/Chicago", "Illinois", "IL", true, true},
    {"indiana", "America/Indiana/Indianapolis", "Indiana", "IN", true, true},
    {"in", "America/Indiana/Indianapolis", "Indiana", "IN", false, true},
    {"iowa", "America/Chicago", "Iowa", "IA", true, true},
    {"ia", "America/Chicago", "Iowa", "IA", true, true},
    {"kansas", "America/Chicago", "Kansas", "KS", true, true},
    {"ks", "America/Chicago", "Kansas", "KS", true, true},
    {"kentucky", "America/New_York", "Kentucky", "KY", true, true},
    {"ky", "America/New_York", "Kentucky", "KY", true, true},
    {"louisiana", "America/Chicago", "Louisiana", "LA", true, true},
    {"la", "America/Chicago", "Louisiana", "LA", false, true},
    {"maine", "America/New_York", "Maine", "ME", true, true},
    {"me", "America/New_York", "Maine", "ME", false, true},
    {"maryland", "America/New_York", "Maryland", "MD", true, true},
    {"md", "America/New_York", "Maryland", "MD", true, true},
    {"massachusetts", "America/New_York", "Massachusetts", "MA", true, true},
    {"ma", "America/New_York", "Massachusetts", "MA", false, true},
    {"michigan", "America/Detroit", "Michigan", "MI", true, true},
    {"mi", "America/Detroit", "Michigan", "MI", true, true},
    {"minnesota", "America/Chicago", "Minnesota", "MN", true, true},
    {"mn", "America/Chicago", "Minnesota", "MN", true, true},
    {"mississippi", "America/Chicago", "Mississippi", "MS", true, true},
    {"ms", "America/Chicago", "Mississippi", "MS", true, true},
    {"missouri", "America/Chicago", "Missouri", "MO", true, true},
    {"mo", "America/Chicago", "Missouri", "MO", true, true},
    {"montana", "America/Denver", "Montana", "MT", true, true},
    {"mt", "America/Denver", "Montana", "MT", false, true},
    {"nebraska", "America/Chicago", "Nebraska", "NE", true, true},
    {"ne", "America/Chicago", "Nebraska", "NE", true, true},
    {"nevada", "America/Los_Angeles", "Nevada", "NV", true, true},
    {"nv", "America/Los_Angeles", "Nevada", "NV", true, true},
    {"new hampshire", "America/New_York", "New Hampshire", "NH", true, true},
    {"nh", "America/New_York", "New Hampshire", "NH", true, true},
    {"new jersey", "America/New_York", "New Jersey", "NJ", true, true},
    {"nj", "America/New_York", "New Jersey", "NJ", true, true},
    {"new mexico", "America/Denver", "New Mexico", "NM", true, true},
    {"nm", "America/Denver", "New Mexico", "NM", true, true},
    {"new york", "America/New_York", "New York", "NY", true, true},
    {"ny", "America/New_York", "New York", "NY", true, true},
    {"north carolina", "America/New_York", "North Carolina", "NC", true, true},
    {"nc", "America/New_York", "North Carolina", "NC", true, true},
    {"north dakota", "America/Chicago", "North Dakota", "ND", true, true},
    {"nd", "America/Chicago", "North Dakota", "ND", true, true},
    {"ohio", "America/New_York", "Ohio", "OH", true, true},
    {"oh", "America/New_York", "Ohio", "OH", false, true},
    {"oklahoma", "America/Chicago", "Oklahoma", "OK", true, true},
    {"ok", "America/Chicago", "Oklahoma", "OK", false, true},
    {"oregon", "America/Los_Angeles", "Oregon", "OR", true, true},
    {"or", "America/Los_Angeles", "Oregon", "OR", false, true},
    {"pennsylvania", "America/New_York", "Pennsylvania", "PA", true, true},
    {"pa", "America/New_York", "Pennsylvania", "PA", true, true},
    {"puerto rico", "America/Puerto_Rico", "Puerto Rico", "PR", true, true},
    {"pr", "America/Puerto_Rico", "Puerto Rico", "PR", true, true},
    {"rhode island", "America/New_York", "Rhode Island", "RI", true, true},
    {"ri", "America/New_York", "Rhode Island", "RI", true, true},
    {"south carolina", "America/New_York", "South Carolina", "SC", true, true},
    {"sc", "America/New_York", "South Carolina", "SC", true, true},
    {"south dakota", "America/Chicago", "South Dakota", "SD", true, true},
    {"sd", "America/Chicago", "South Dakota", "SD", true, true},
    {"tennessee", "America/Chicago", "Tennessee", "TN", true, true},
    {"tn", "America/Chicago", "Tennessee", "TN", true, true},
    {"texas", "America/Chicago", "Texas", "TX", true, true},
    {"tx", "America/Chicago", "Texas", "TX", true, true},
    {"utah", "America/Denver", "Utah", "UT", true, true},
    {"ut", "America/Denver", "Utah", "UT", true, true},
    {"vermont", "America/New_York", "Vermont", "VT", true, true},
    {"vt", "America/New_York", "Vermont", "VT", true, true},
    {"virginia", "America/New_York", "Virginia", "VA", true, true},
    {"va", "America/New_York", "Virginia", "VA", true, true},
    {"washington", "America/Los_Angeles", "Washington", "WA", true, true},
    {"wa", "America/Los_Angeles", "Washington", "WA", true, true},
    {"west virginia", "America/New_York", "West Virginia", "WV", true, true},
    {"wv", "America/New_York", "West Virginia", "WV", true, true},
    {"wisconsin", "America/Chicago", "Wisconsin", "WI", true, true},
    {"wi", "America/Chicago", "Wisconsin", "WI", true, true},
    {"wyoming", "America/Denver", "Wyoming", "WY", true, true},
    {"wy", "America/Denver", "Wyoming", "WY", true, true},

    // Canadian Provinces & Territories
    {"alberta", "America/Edmonton", "Alberta", "AB", true, true},
    {"ab", "America/Edmonton", "Alberta", "AB", false, true},
    {"british columbia", "America/Vancouver", "British Columbia", "BC", true,
     true},
    {"bc", "America/Vancouver", "British Columbia", "BC", true, true},
    {"manitoba", "America/Winnipeg", "Manitoba", "MB", true, true},
    {"mb", "America/Winnipeg", "Manitoba", "MB", false, true},
    {"new brunswick", "America/Halifax", "New Brunswick", "NB", true, true},
    {"nb", "America/Halifax", "New Brunswick", "NB", false, true},
    {"newfoundland", "America/St_Johns", "Newfoundland and Labrador", "NL",
     true, true},
    {"newfoundland and labrador", "America/St_Johns",
     "Newfoundland and Labrador", "NL", true, true},
    {"nl", "America/St_Johns", "Newfoundland and Labrador", "NL", false, true},
    {"nova scotia", "America/Halifax", "Nova Scotia", "NS", true, true},
    {"ns", "America/Halifax", "Nova Scotia", "NS", false, true},
    {"northwest territories", "America/Yellowknife", "Northwest Territories",
     "NT", true, true},
    {"nt", "America/Yellowknife", "Northwest Territories", "NT", false, true},
    {"nunavut", "America/Iqaluit", "Nunavut", "NU", true, true},
    {"nu", "America/Iqaluit", "Nunavut", "NU", false, true},
    {"ontario", "America/Toronto", "Ontario", "ON", true, true},
    {"on", "America/Toronto", "Ontario", "ON", false, true},
    {"prince edward island", "America/Halifax", "Prince Edward Island", "PE",
     true, true},
    {"pe", "America/Halifax", "Prince Edward Island", "PE", false, true},
    {"quebec", "America/Toronto", "Quebec", "QC", true, true},
    {"qc", "America/Toronto", "Quebec", "QC", true, true},
    {"saskatchewan", "America/Regina", "Saskatchewan", "SK", true, true},
    {"sk", "America/Regina", "Saskatchewan", "SK", true, true},
    {"yukon", "America/Whitehorse", "Yukon", "YT", true, true},
    {"yt", "America/Whitehorse", "Yukon", "YT", false, true},

    // Australian States & Territories
    {"new south wales", "Australia/Sydney", "New South Wales", "NSW", true,
     true},
    {"nsw", "Australia/Sydney", "New South Wales", "NSW", true, true},
    {"victoria", "Australia/Melbourne", "Victoria", "VIC", true, true},
    {"vic", "Australia/Melbourne", "Victoria", "VIC", true, true},
    {"queensland", "Australia/Brisbane", "Queensland", "QLD", true, true},
    {"qld", "Australia/Brisbane", "Queensland", "QLD", true, true},
    {"western australia", "Australia/Perth", "Western Australia", "WA", true,
     true},
    {"south australia", "Australia/Adelaide", "South Australia", "SA", true,
     true},
    {"tasmania", "Australia/Hobart", "Tasmania", "TAS", true, true},
    {"tas", "Australia/Hobart", "Tasmania", "TAS", true, true},
    {"act", "Australia/Sydney", "Australian Capital Territory", "ACT", true,
     true},

    // Single-timezone countries & territories
    {"uk", "Europe/London", "United Kingdom", "UK", true, true},
    {"gb", "Europe/London", "United Kingdom", "UK", true, true},
    {"united kingdom", "Europe/London", "United Kingdom", "UK", true, true},
    {"britain", "Europe/London", "United Kingdom", "UK", true, true},
    {"england", "Europe/London", "England", "England", true, true},
    {"scotland", "Europe/London", "Scotland", "Scotland", true, true},
    {"wales", "Europe/London", "Wales", "Wales", true, true},
    {"ireland", "Europe/Dublin", "Ireland", "Ireland", true, true},
    {"ie", "Europe/Dublin", "Ireland", "Ireland", true, true},
    {"portugal", "Europe/Lisbon", "Portugal", "Portugal", true, true},
    {"pt", "Europe/Lisbon", "Portugal", "Portugal", true, true},
    {"spain", "Europe/Madrid", "Spain", "Spain", true, true},
    {"es", "Europe/Madrid", "Spain", "Spain", true, true},
    {"france", "Europe/Paris", "France", "France", true, true},
    {"fr", "Europe/Paris", "France", "France", true, true},
    {"belgium", "Europe/Brussels", "Belgium", "Belgium", true, true},
    {"be", "Europe/Brussels", "Belgium", "Belgium", false, true},
    {"netherlands", "Europe/Amsterdam", "Netherlands", "Netherlands", true,
     true},
    {"holland", "Europe/Amsterdam", "Netherlands", "Netherlands", true, true},
    {"germany", "Europe/Berlin", "Germany", "Germany", true, true},
    {"switzerland", "Europe/Zurich", "Switzerland", "Switzerland", true, true},
    {"ch", "Europe/Zurich", "Switzerland", "Switzerland", true, true},
    {"austria", "Europe/Vienna", "Austria", "Austria", true, true},
    {"at", "Europe/Vienna", "Austria", "Austria", false, true},
    {"italy", "Europe/Rome", "Italy", "Italy", true, true},
    {"it", "Europe/Rome", "Italy", "Italy", false, true},
    {"poland", "Europe/Warsaw", "Poland", "Poland", true, true},
    {"pl", "Europe/Warsaw", "Poland", "Poland", true, true},
    {"czechia", "Europe/Prague", "Czechia", "Czechia", true, true},
    {"czech republic", "Europe/Prague", "Czech Republic", "Czechia", true,
     true},
    {"cz", "Europe/Prague", "Czechia", "Czechia", true, true},
    {"hungary", "Europe/Budapest", "Hungary", "Hungary", true, true},
    {"sweden", "Europe/Stockholm", "Sweden", "Sweden", true, true},
    {"se", "Europe/Stockholm", "Sweden", "Sweden", true, true},
    {"norway", "Europe/Oslo", "Norway", "Norway", true, true},
    {"no", "Europe/Oslo", "Norway", "Norway", false, true},
    {"denmark", "Europe/Copenhagen", "Denmark", "Denmark", true, true},
    {"dk", "Europe/Copenhagen", "Denmark", "Denmark", true, true},
    {"finland", "Europe/Helsinki", "Finland", "Finland", true, true},
    {"fi", "Europe/Helsinki", "Finland", "Finland", true, true},
    {"greece", "Europe/Athens", "Greece", "Greece", true, true},
    {"gr", "Europe/Athens", "Greece", "Greece", true, true},
    {"romania", "Europe/Bucharest", "Romania", "Romania", true, true},
    {"bulgaria", "Europe/Sofia", "Bulgaria", "Bulgaria", true, true},
    {"croatia", "Europe/Zagreb", "Croatia", "Croatia", true, true},
    {"serbia", "Europe/Belgrade", "Serbia", "Serbia", true, true},
    {"slovakia", "Europe/Bratislava", "Slovakia", "Slovakia", true, true},
    {"slovenia", "Europe/Ljubljana", "Slovenia", "Slovenia", true, true},
    {"ukraine", "Europe/Kyiv", "Ukraine", "Ukraine", true, true},
    {"ua", "Europe/Kyiv", "Ukraine", "Ukraine", true, true},
    {"turkey", "Europe/Istanbul", "Turkey", "Turkey", true, true},
    {"tr", "Europe/Istanbul", "Turkey", "Turkey", true, true},
    {"iceland", "Atlantic/Reykjavik", "Iceland", "Iceland", true, true},
    {"israel", "Asia/Jerusalem", "Israel", "Israel", true, true},
    {"uae", "Asia/Dubai", "UAE", "UAE", true, true},
    {"united arab emirates", "Asia/Dubai", "United Arab Emirates", "UAE", true,
     true},
    {"ae", "Asia/Dubai", "UAE", "UAE", true, true},
    {"saudi arabia", "Asia/Riyadh", "Saudi Arabia", "Saudi Arabia", true, true},
    {"qatar", "Asia/Qatar", "Qatar", "Qatar", true, true},
    {"kuwait", "Asia/Kuwait", "Kuwait", "Kuwait", true, true},
    {"egypt", "Africa/Cairo", "Egypt", "Egypt", true, true},
    {"eg", "Africa/Cairo", "Egypt", "Egypt", true, true},
    {"south africa", "Africa/Johannesburg", "South Africa", "South Africa",
     true, true},
    {"za", "Africa/Johannesburg", "South Africa", "South Africa", true, true},
    {"nigeria", "Africa/Lagos", "Nigeria", "Nigeria", true, true},
    {"kenya", "Africa/Nairobi", "Kenya", "Kenya", true, true},
    {"morocco", "Africa/Casablanca", "Morocco", "Morocco", true, true},
    {"iran", "Asia/Tehran", "Iran", "Iran", true, true},
    {"pakistan", "Asia/Karachi", "Pakistan", "Pakistan", true, true},
    {"india", "Asia/Kolkata", "India", "India", true, true},
    {"bangladesh", "Asia/Dhaka", "Bangladesh", "Bangladesh", true, true},
    {"sri lanka", "Asia/Colombo", "Sri Lanka", "Sri Lanka", true, true},
    {"nepal", "Asia/Kathmandu", "Nepal", "Nepal", true, true},
    {"thailand", "Asia/Bangkok", "Thailand", "Thailand", true, true},
    {"vietnam", "Asia/Ho_Chi_Minh", "Vietnam", "Vietnam", true, true},
    {"vn", "Asia/Ho_Chi_Minh", "Vietnam", "Vietnam", true, true},
    {"malaysia", "Asia/Kuala_Lumpur", "Malaysia", "Malaysia", true, true},
    {"my", "Asia/Kuala_Lumpur", "Malaysia", "Malaysia", false, true},
    {"singapore", "Asia/Singapore", "Singapore", "Singapore", true, true},
    {"sg", "Asia/Singapore", "Singapore", "Singapore", true, true},
    {"philippines", "Asia/Manila", "Philippines", "Philippines", true, true},
    {"ph", "Asia/Manila", "Philippines", "Philippines", true, true},
    {"china", "Asia/Shanghai", "China", "China", true, true},
    {"cn", "Asia/Shanghai", "China", "China", true, true},
    {"hong kong", "Asia/Hong_Kong", "Hong Kong", "Hong Kong", true, true},
    {"hk", "Asia/Hong_Kong", "Hong Kong", "Hong Kong", true, true},
    {"taiwan", "Asia/Taipei", "Taiwan", "Taiwan", true, true},
    {"tw", "Asia/Taipei", "Taiwan", "Taiwan", true, true},
    {"japan", "Asia/Tokyo", "Japan", "Japan", true, true},
    {"jp", "Asia/Tokyo", "Japan", "Japan", true, true},
    {"south korea", "Asia/Seoul", "South Korea", "South Korea", true, true},
    {"korea", "Asia/Seoul", "South Korea", "South Korea", true, true},
    {"kr", "Asia/Seoul", "South Korea", "South Korea", true, true},
    {"new zealand", "Pacific/Auckland", "New Zealand", "New Zealand", true,
     true},
    {"nz", "Pacific/Auckland", "New Zealand", "New Zealand", true, true},
    {"argentina", "America/Argentina/Buenos_Aires", "Argentina", "Argentina",
     true, true},
    {"chile", "America/Santiago", "Chile", "Chile", true, true},
    {"cl", "America/Santiago", "Chile", "Chile", true, true},
    {"colombia", "America/Bogota", "Colombia", "Colombia", true, true},
    {"peru", "America/Lima", "Peru", "Peru", true, true},
    {"venezuela", "America/Caracas", "Venezuela", "Venezuela", true, true},
    {"uruguay", "America/Montevideo", "Uruguay", "Uruguay", true, true},
    {"uy", "America/Montevideo", "Uruguay", "Uruguay", true, true},
    {"costa rica", "America/Costa_Rica", "Costa Rica", "Costa Rica", true,
     true},
    {"cr", "America/Costa_Rica", "Costa Rica", "Costa Rica", true, true},
    {"panama", "America/Panama", "Panama", "Panama", true, true},
    {"cuba", "America/Havana", "Cuba", "Cuba", true, true},
    {"jamaica", "America/Jamaica", "Jamaica", "Jamaica", true, true},
    {"dominican republic", "America/Santo_Domingo", "Dominican Republic",
     "Dominican Republic", true, true},

    // Multi-timezone countries (city suffix lookup only; don't guess unknown)
    {"us", "America/New_York", "United States", "US", false, false,
     QLocale::UnitedStates},
    {"usa", "America/New_York", "United States", "USA", false, false,
     QLocale::UnitedStates},
    {"united states", "America/New_York", "United States", "USA", false, false,
     QLocale::UnitedStates},
    {"canada", "America/Toronto", "Canada", "Canada", false, false,
     QLocale::Canada},
    {"australia", "Australia/Sydney", "Australia", "Australia", false, false,
     QLocale::Australia},
    {"au", "Australia/Sydney", "Australia", "Australia", false, false,
     QLocale::Australia},
    {"russia", "Europe/Moscow", "Russia", "Russia", false, false,
     QLocale::Russia},
    {"ru", "Europe/Moscow", "Russia", "Russia", false, false,
     QLocale::Russia},
    {"brazil", "America/Sao_Paulo", "Brazil", "Brazil", false, false,
     QLocale::Brazil},
    {"br", "America/Sao_Paulo", "Brazil", "Brazil", false, false,
     QLocale::Brazil},
    {"mexico", "America/Mexico_City", "Mexico", "Mexico", false, false,
     QLocale::Mexico},
    {"mx", "America/Mexico_City", "Mexico", "Mexico", false, false,
     QLocale::Mexico},
    {"indonesia", "Asia/Jakarta", "Indonesia", "Indonesia", false, false,
     QLocale::Indonesia},
};

constexpr CityEntry kCities[] = {
    // Existing major cities + US state capitals + major US/global metros
    {"new york", "America/New_York", "New York"},
    {"new york city", "America/New_York", "New York"},
    {"nyc", "America/New_York", "New York"},
    {"boston", "America/New_York", "Boston"},
    {"miami", "America/New_York", "Miami"},
    {"washington", "America/New_York", "Washington, DC"},
    {"washington dc", "America/New_York", "Washington, DC"},
    {"washington d c", "America/New_York", "Washington, DC"},
    {"atlanta", "America/New_York", "Atlanta"},
    {"philadelphia", "America/New_York", "Philadelphia"},
    {"pittsburgh", "America/New_York", "Pittsburgh"},
    {"detroit", "America/Detroit", "Detroit"},
    {"cleveland", "America/New_York", "Cleveland"},
    {"cincinnati", "America/New_York", "Cincinnati"},
    {"columbus", "America/New_York", "Columbus"},
    {"charlotte", "America/New_York", "Charlotte"},
    {"raleigh", "America/New_York", "Raleigh"},
    {"tampa", "America/New_York", "Tampa"},
    {"orlando", "America/New_York", "Orlando"},
    {"jacksonville", "America/New_York", "Jacksonville"},
    {"tallahassee", "America/New_York", "Tallahassee"},
    {"columbia", "America/New_York", "Columbia"},
    {"richmond", "America/New_York", "Richmond"},
    {"baltimore", "America/New_York", "Baltimore"},
    {"annapolis", "America/New_York", "Annapolis"},
    {"dover", "America/New_York", "Dover"},
    {"newark", "America/New_York", "Newark"},
    {"trenton", "America/New_York", "Trenton"},
    {"hartford", "America/New_York", "Hartford"},
    {"providence", "America/New_York", "Providence"},
    {"concord", "America/New_York", "Concord"},
    {"montpelier", "America/New_York", "Montpelier"},
    {"augusta", "America/New_York", "Augusta"},
    {"harrisburg", "America/New_York", "Harrisburg"},
    {"albany", "America/New_York", "Albany"},
    {"buffalo", "America/New_York", "Buffalo"},
    {"rochester", "America/New_York", "Rochester"},
    {"lansing", "America/Detroit", "Lansing"},
    {"indianapolis", "America/Indiana/Indianapolis", "Indianapolis"},
    {"frankfort", "America/New_York", "Frankfort"},
    {"louisville", "America/New_York", "Louisville"},
    {"lexington", "America/New_York", "Lexington"},
    {"knoxville", "America/New_York", "Knoxville"},
    {"chattanooga", "America/New_York", "Chattanooga"},
    {"charleston", "America/New_York", "Charleston"},
    {"san juan", "America/Puerto_Rico", "San Juan"},

    {"chicago", "America/Chicago", "Chicago"},
    {"springfield", "America/Chicago", "Springfield"},
    {"austin", "America/Chicago", "Austin"},
    {"dallas", "America/Chicago", "Dallas"},
    {"houston", "America/Chicago", "Houston"},
    {"san antonio", "America/Chicago", "San Antonio"},
    {"fort worth", "America/Chicago", "Fort Worth"},
    {"little rock", "America/Chicago", "Little Rock"},
    {"fayetteville", "America/Chicago", "Fayetteville"},
    {"bentonville", "America/Chicago", "Bentonville"},
    {"baton rouge", "America/Chicago", "Baton Rouge"},
    {"new orleans", "America/Chicago", "New Orleans"},
    {"jackson", "America/Chicago", "Jackson"},
    {"montgomery", "America/Chicago", "Montgomery"},
    {"birmingham", "America/Chicago", "Birmingham"},
    {"huntsville", "America/Chicago", "Huntsville"},
    {"nashville", "America/Chicago", "Nashville"},
    {"memphis", "America/Chicago", "Memphis"},
    {"minneapolis", "America/Chicago", "Minneapolis"},
    {"st paul", "America/Chicago", "St. Paul"},
    {"saint paul", "America/Chicago", "St. Paul"},
    {"madison", "America/Chicago", "Madison"},
    {"milwaukee", "America/Chicago", "Milwaukee"},
    {"des moines", "America/Chicago", "Des Moines"},
    {"st louis", "America/Chicago", "St. Louis"},
    {"saint louis", "America/Chicago", "St. Louis"},
    {"kansas city", "America/Chicago", "Kansas City"},
    {"jefferson city", "America/Chicago", "Jefferson City"},
    {"omaha", "America/Chicago", "Omaha"},
    {"lincoln", "America/Chicago", "Lincoln"},
    {"topeka", "America/Chicago", "Topeka"},
    {"wichita", "America/Chicago", "Wichita"},
    {"oklahoma city", "America/Chicago", "Oklahoma City"},
    {"tulsa", "America/Chicago", "Tulsa"},
    {"fargo", "America/Chicago", "Fargo"},
    {"bismarck", "America/Chicago", "Bismarck"},
    {"sioux falls", "America/Chicago", "Sioux Falls"},
    {"pierre", "America/Chicago", "Pierre"},

    {"denver", "America/Denver", "Denver"},
    {"boulder", "America/Denver", "Boulder"},
    {"colorado springs", "America/Denver", "Colorado Springs"},
    {"salt lake city", "America/Denver", "Salt Lake City"},
    {"albuquerque", "America/Denver", "Albuquerque"},
    {"santa fe", "America/Denver", "Santa Fe"},
    {"cheyenne", "America/Denver", "Cheyenne"},
    {"helena", "America/Denver", "Helena"},
    {"billings", "America/Denver", "Billings"},
    {"boise", "America/Boise", "Boise"},
    {"el paso", "America/Denver", "El Paso"},
    {"rapid city", "America/Denver", "Rapid City"},
    {"phoenix", "America/Phoenix", "Phoenix"},
    {"tucson", "America/Phoenix", "Tucson"},

    {"san francisco", "America/Los_Angeles", "San Francisco"},
    {"sf", "America/Los_Angeles", "San Francisco"},
    {"los angeles", "America/Los_Angeles", "Los Angeles"},
    {"la", "America/Los_Angeles", "Los Angeles"},
    {"san diego", "America/Los_Angeles", "San Diego"},
    {"san jose", "America/Los_Angeles", "San Jose"},
    {"oakland", "America/Los_Angeles", "Oakland"},
    {"sacramento", "America/Los_Angeles", "Sacramento"},
    {"fresno", "America/Los_Angeles", "Fresno"},
    {"las vegas", "America/Los_Angeles", "Las Vegas"},
    {"reno", "America/Los_Angeles", "Reno"},
    {"carson city", "America/Los_Angeles", "Carson City"},
    {"portland", "America/Los_Angeles", "Portland"},
    {"salem", "America/Los_Angeles", "Salem"},
    {"seattle", "America/Los_Angeles", "Seattle"},
    {"olympia", "America/Los_Angeles", "Olympia"},
    {"spokane", "America/Los_Angeles", "Spokane"},
    {"honolulu", "Pacific/Honolulu", "Honolulu"},
    {"anchorage", "America/Anchorage", "Anchorage"},
    {"juneau", "America/Anchorage", "Juneau"},
    {"fairbanks", "America/Anchorage", "Fairbanks"},

    // Canada & Latin America
    {"toronto", "America/Toronto", "Toronto"},
    {"montreal", "America/Toronto", "Montreal"},
    {"ottawa", "America/Toronto", "Ottawa"},
    {"quebec city", "America/Toronto", "Quebec City"},
    {"vancouver", "America/Vancouver", "Vancouver"},
    {"calgary", "America/Edmonton", "Calgary"},
    {"edmonton", "America/Edmonton", "Edmonton"},
    {"winnipeg", "America/Winnipeg", "Winnipeg"},
    {"halifax", "America/Halifax", "Halifax"},
    {"st johns", "America/St_Johns", "St. John's"},
    {"mexico city", "America/Mexico_City", "Mexico City"},
    {"guadalajara", "America/Mexico_City", "Guadalajara"},
    {"monterrey", "America/Monterrey", "Monterrey"},
    {"cancun", "America/Cancun", "Cancún"},
    {"tijuana", "America/Tijuana", "Tijuana"},
    {"sao paulo", "America/Sao_Paulo", "São Paulo"},
    {"rio de janeiro", "America/Sao_Paulo", "Rio de Janeiro"},
    {"buenos aires", "America/Argentina/Buenos_Aires", "Buenos Aires"},
    {"santiago", "America/Santiago", "Santiago"},
    {"bogota", "America/Bogota", "Bogotá"},
    {"lima", "America/Lima", "Lima"},
    {"caracas", "America/Caracas", "Caracas"},
    {"havana", "America/Havana", "Havana"},
    {"panama city", "America/Panama", "Panama City"},

    // Europe
    {"london", "Europe/London", "London"},
    {"manchester", "Europe/London", "Manchester"},
    {"edinburgh", "Europe/London", "Edinburgh"},
    {"dublin", "Europe/Dublin", "Dublin"},
    {"lisbon", "Europe/Lisbon", "Lisbon"},
    {"madrid", "Europe/Madrid", "Madrid"},
    {"barcelona", "Europe/Madrid", "Barcelona"},
    {"paris", "Europe/Paris", "Paris"},
    {"lyon", "Europe/Paris", "Lyon"},
    {"marseille", "Europe/Paris", "Marseille"},
    {"brussels", "Europe/Brussels", "Brussels"},
    {"amsterdam", "Europe/Amsterdam", "Amsterdam"},
    {"berlin", "Europe/Berlin", "Berlin"},
    {"munich", "Europe/Berlin", "Munich"},
    {"frankfurt", "Europe/Berlin", "Frankfurt"},
    {"hamburg", "Europe/Berlin", "Hamburg"},
    {"zurich", "Europe/Zurich", "Zurich"},
    {"geneva", "Europe/Zurich", "Geneva"},
    {"vienna", "Europe/Vienna", "Vienna"},
    {"rome", "Europe/Rome", "Rome"},
    {"milan", "Europe/Rome", "Milan"},
    {"florence", "Europe/Rome", "Florence"},
    {"venice", "Europe/Rome", "Venice"},
    {"naples", "Europe/Rome", "Naples"},
    {"prague", "Europe/Prague", "Prague"},
    {"budapest", "Europe/Budapest", "Budapest"},
    {"warsaw", "Europe/Warsaw", "Warsaw"},
    {"stockholm", "Europe/Stockholm", "Stockholm"},
    {"oslo", "Europe/Oslo", "Oslo"},
    {"copenhagen", "Europe/Copenhagen", "Copenhagen"},
    {"helsinki", "Europe/Helsinki", "Helsinki"},
    {"reykjavik", "Atlantic/Reykjavik", "Reykjavik"},
    {"athens", "Europe/Athens", "Athens"},
    {"istanbul", "Europe/Istanbul", "Istanbul"},
    {"moscow", "Europe/Moscow", "Moscow"},
    {"kyiv", "Europe/Kyiv", "Kyiv"},

    // Middle East, Africa, Asia & Oceania
    {"cairo", "Africa/Cairo", "Cairo"},
    {"johannesburg", "Africa/Johannesburg", "Johannesburg"},
    {"cape town", "Africa/Johannesburg", "Cape Town"},
    {"lagos", "Africa/Lagos", "Lagos"},
    {"nairobi", "Africa/Nairobi", "Nairobi"},
    {"dubai", "Asia/Dubai", "Dubai"},
    {"riyadh", "Asia/Riyadh", "Riyadh"},
    {"doha", "Asia/Qatar", "Doha"},
    {"tel aviv", "Asia/Jerusalem", "Tel Aviv"},
    {"jerusalem", "Asia/Jerusalem", "Jerusalem"},
    {"tehran", "Asia/Tehran", "Tehran"},
    {"karachi", "Asia/Karachi", "Karachi"},
    {"lahore", "Asia/Karachi", "Lahore"},
    {"mumbai", "Asia/Kolkata", "Mumbai"},
    {"delhi", "Asia/Kolkata", "Delhi"},
    {"bangalore", "Asia/Kolkata", "Bangalore"},
    {"dhaka", "Asia/Dhaka", "Dhaka"},
    {"bangkok", "Asia/Bangkok", "Bangkok"},
    {"ho chi minh", "Asia/Ho_Chi_Minh", "Ho Chi Minh City"},
    {"hanoi", "Asia/Ho_Chi_Minh", "Hanoi"},
    {"kuala lumpur", "Asia/Kuala_Lumpur", "Kuala Lumpur"},
    {"singapore", "Asia/Singapore", "Singapore"},
    {"jakarta", "Asia/Jakarta", "Jakarta"},
    {"bali", "Asia/Makassar", "Bali"},
    {"manila", "Asia/Manila", "Manila"},
    {"hong kong", "Asia/Hong_Kong", "Hong Kong"},
    {"shanghai", "Asia/Shanghai", "Shanghai"},
    {"beijing", "Asia/Shanghai", "Beijing"},
    {"shenzhen", "Asia/Shanghai", "Shenzhen"},
    {"guangzhou", "Asia/Shanghai", "Guangzhou"},
    {"chengdu", "Asia/Shanghai", "Chengdu"},
    {"taipei", "Asia/Taipei", "Taipei"},
    {"seoul", "Asia/Seoul", "Seoul"},
    {"busan", "Asia/Seoul", "Busan"},
    {"tokyo", "Asia/Tokyo", "Tokyo"},
    {"osaka", "Asia/Tokyo", "Osaka"},
    {"kyoto", "Asia/Tokyo", "Kyoto"},
    {"nagoya", "Asia/Tokyo", "Nagoya"},
    {"sydney", "Australia/Sydney", "Sydney"},
    {"melbourne", "Australia/Melbourne", "Melbourne"},
    {"brisbane", "Australia/Brisbane", "Brisbane"},
    {"perth", "Australia/Perth", "Perth"},
    {"adelaide", "Australia/Adelaide", "Adelaide"},
    {"auckland", "Pacific/Auckland", "Auckland"},
    {"wellington", "Pacific/Auckland", "Wellington"},
};

struct ResolvedZone {
  QTimeZone tz;
  QString label;
};

QString NormalizeLocation(QStringView raw) {
  QString s = raw.trimmed().toString();
  while (s.endsWith(u'?')) {
    s.chop(1);
    s = s.trimmed();
  }
  s.remove(u'\'');
  s.remove(u'\u2019');
  s.replace(u'.', u' ');
  static const QRegularExpression ws_re(QStringLiteral("\\s+"));
  s.replace(ws_re, QStringLiteral(" "));
  return s.trimmed().toLower();
}

QString StripCommasAndNormalize(const QString& s) {
  QString out = s;
  out.replace(u',', u' ');
  static const QRegularExpression ws_re(QStringLiteral("\\s+"));
  out.replace(ws_re, QStringLiteral(" "));
  return out.trimmed();
}

QString TitleCaseWords(const QString& s) {
  QString out;
  out.reserve(s.size());
  bool cap_next = true;
  for (QChar c : s) {
    if (c.isSpace() || c == u'-' || c == u'/') {
      out.append(c);
      cap_next = true;
    } else if (cap_next) {
      out.append(c.toUpper());
      cap_next = false;
    } else {
      out.append(c.toLower());
    }
  }
  return out;
}

bool IsStopwordOnly(const QString& s) {
  return s == QLatin1StringView("in") || s == QLatin1StringView("at") ||
         s == QLatin1StringView("to") || s == QLatin1StringView("for") ||
         s == QLatin1StringView("of") || s == QLatin1StringView("the") ||
         s == QLatin1StringView("on") || s == QLatin1StringView("is");
}

bool IsPlausibleCityPart(const QString& city) {
  if (city.isEmpty() || IsStopwordOnly(city)) return false;
  static const QRegularExpression valid_city_re(
      QStringLiteral("^[\\p{L}][\\p{L}\\s'\\-]*$"));
  if (!valid_city_re.match(city).hasMatch()) return false;
  const QStringList words = city.split(u' ', Qt::SkipEmptyParts);
  return words.size() >= 1 && words.size() <= 4;
}

std::optional<ResolvedZone> LookupCityOverride(const QString& key) {
  for (const auto& entry : kCityRegionOverrides) {
    if (key == QLatin1StringView(entry.key)) {
      QTimeZone tz{QByteArray(entry.iana_id)};
      if (tz.isValid()) {
        return ResolvedZone{tz, QString::fromUtf8(entry.label)};
      }
    }
  }
  return std::nullopt;
}

std::optional<ResolvedZone> LookupCity(const QString& key) {
  for (const auto& entry : kCities) {
    if (key == QLatin1StringView(entry.key)) {
      QTimeZone tz{QByteArray(entry.iana_id)};
      if (tz.isValid()) {
        return ResolvedZone{tz, QString::fromUtf8(entry.label)};
      }
    }
  }
  return std::nullopt;
}

const RegionEntry* LookupRegion(const QString& key) {
  for (const auto& r : kRegions) {
    if (key == QLatin1StringView(r.key)) {
      return &r;
    }
  }
  return nullptr;
}

std::optional<ResolvedZone> FindIanaCityZone(const QString& lower_city) {
  static const QHash<QString, QByteArray> kIanaCities = [] {
    QHash<QString, QByteArray> map;
    static constexpr const char* kPrefixes[] = {
        "America/",   "Europe/", "Asia/",     "Pacific/",
        "Australia/", "Africa/", "Atlantic/", "Indian/",
    };
    const QList<QByteArray> all_ids = QTimeZone::availableTimeZoneIds();
    for (const QByteArray& id : all_ids) {
      bool ok_prefix = false;
      for (const char* prefix : kPrefixes) {
        if (id.startsWith(prefix)) {
          ok_prefix = true;
          break;
        }
      }
      if (!ok_prefix) continue;
      const int slash = id.lastIndexOf('/');
      if (slash < 0 || slash + 1 >= id.size()) continue;
      QString seg = QString::fromLatin1(id.mid(slash + 1))
                        .replace(u'_', u' ')
                        .toLower();
      if (!seg.isEmpty() && !map.contains(seg)) {
        map.insert(seg, id);
      }
    }
    return map;
  }();

  const auto it = kIanaCities.constFind(lower_city);
  if (it == kIanaCities.constEnd()) return std::nullopt;
  QTimeZone tz(it.value());
  if (!tz.isValid()) return std::nullopt;
  return ResolvedZone{tz, TitleCaseWords(lower_city)};
}

std::optional<ResolvedZone> ResolveCityWithRegion(const QString& city_part,
                                                  const QString& region_part) {
  if (!IsPlausibleCityPart(city_part)) return std::nullopt;
  const RegionEntry* region = LookupRegion(region_part);
  if (!region) return std::nullopt;

  const QString combined = city_part + u' ' + region_part;
  if (auto ov = LookupCityOverride(combined)) {
    return ov;
  }

  if (!region->allow_unknown_city_fallback) {
    const QLocale::Territory expected_territory = region->territory;
    if (auto c = LookupCity(city_part)) {
      if (expected_territory == QLocale::AnyTerritory ||
          c->tz.territory() == expected_territory) {
        return ResolvedZone{
            c->tz,
            QString("%1, %2").arg(c->label,
                                  QString::fromUtf8(region->suffix_label))};
      }
    }
    if (auto iana = FindIanaCityZone(city_part)) {
      if (expected_territory == QLocale::AnyTerritory ||
          iana->tz.territory() == expected_territory) {
        return ResolvedZone{
            iana->tz,
            QString("%1, %2")
                .arg(iana->label, QString::fromUtf8(region->suffix_label))};
      }
    }
    return std::nullopt;
  }

  QTimeZone tz{QByteArray(region->iana_id)};
  if (!tz.isValid()) return std::nullopt;
  return ResolvedZone{
      tz, QString("%1, %2")
              .arg(TitleCaseWords(city_part),
                   QString::fromUtf8(region->suffix_label))};
}

std::optional<ResolvedZone> ResolveZone(QStringView raw) {
  const QString cleaned_punct = raw.trimmed().toString();
  const QString lower = NormalizeLocation(raw);
  if (lower.isEmpty()) return std::nullopt;

  const QString no_comma = StripCommasAndNormalize(lower);
  if (no_comma.isEmpty() || IsStopwordOnly(no_comma)) return std::nullopt;

  // Layer 0: local / here
  if (no_comma == QLatin1StringView("local") ||
      no_comma == QLatin1StringView("here")) {
    QTimeZone local = QTimeZone::systemTimeZone();
    if (!local.isValid()) return std::nullopt;
    return ResolvedZone{local, QStringLiteral("Local")};
  }

  // Layer 1: exact normalized match across aliases, overrides, cities, regions
  for (const auto& alias : kFixedAndZoneAliases) {
    if (no_comma == QLatin1StringView(alias.key)) {
      QTimeZone tz =
          alias.iana_id
              ? QTimeZone(QByteArray(alias.iana_id))
              : QTimeZone::fromSecondsAheadOfUtc(alias.fixed_offset_secs);
      if (tz.isValid()) {
        return ResolvedZone{tz, QString::fromUtf8(alias.label)};
      }
    }
  }

  if (auto ov = LookupCityOverride(no_comma)) {
    return ov;
  }

  if (auto c = LookupCity(no_comma)) {
    return c;
  }

  if (const RegionEntry* region = LookupRegion(no_comma);
      region && region->allow_standalone) {
    QTimeZone tz{QByteArray(region->iana_id)};
    if (tz.isValid()) {
      return ResolvedZone{tz, QString::fromUtf8(region->display_label)};
    }
  }

  // Layer 2: <city>, <region> or <city> <region>
  if (lower.contains(u',')) {
    const qsizetype comma = lower.lastIndexOf(u',');
    const QString city_part = StripCommasAndNormalize(lower.left(comma));
    const QString region_part = StripCommasAndNormalize(lower.mid(comma + 1));
    if (auto resolved = ResolveCityWithRegion(city_part, region_part)) {
      return resolved;
    }
  } else {
    const QStringList words = no_comma.split(u' ', Qt::SkipEmptyParts);
    for (qsizetype tail_len = 3; tail_len >= 1; --tail_len) {
      if (words.size() > tail_len) {
        const QString city_part =
            QStringList(words.mid(0, words.size() - tail_len)).join(u' ');
        const QString region_part =
            QStringList(words.mid(words.size() - tail_len)).join(u' ');
        if (auto resolved = ResolveCityWithRegion(city_part, region_part)) {
          return resolved;
        }
      }
    }
  }

  // Layer 3: direct IANA ID when '/' is present, or IANA city-segment lookup.
  if (cleaned_punct.contains(u'/')) {
    QString direct_cand = cleaned_punct;
    while (direct_cand.endsWith(u'?')) {
      direct_cand.chop(1);
      direct_cand = direct_cand.trimmed();
    }
    static const QHash<QString, QByteArray> kIanaByLowerId = [] {
      QHash<QString, QByteArray> map;
      const QList<QByteArray> all_ids = QTimeZone::availableTimeZoneIds();
      map.reserve(all_ids.size());
      for (const QByteArray& id : all_ids) {
        map.insert(QString::fromLatin1(id).toLower(), id);
      }
      return map;
    }();
    const auto it = kIanaByLowerId.constFind(direct_cand.toLower());
    if (it != kIanaByLowerId.constEnd()) {
      QTimeZone tz(it.value());
      if (tz.isValid()) {
        return ResolvedZone{tz, QString::fromLatin1(it.value())};
      }
    }
  }

  return FindIanaCityZone(no_comma);
}

QString FormatZoneSuffix(const QDateTime& dt, const ResolvedZone& z) {
  const QString abbr = dt.timeZoneAbbreviation();
  const int off_mins = dt.offsetFromUtc() / 60;
  const int abs_mins = std::abs(off_mins);
  const QString sign =
      off_mins >= 0 ? QStringLiteral("+") : QStringLiteral("-");
  const QString utc_off = (abs_mins % 60 == 0)
                              ? QString("UTC%1%2").arg(sign).arg(abs_mins / 60)
                              : QString("UTC%1%2:%3")
                                    .arg(sign)
                                    .arg(abs_mins / 60)
                                    .arg(abs_mins % 60, 2, 10, QChar('0'));
  if (z.label.contains(QStringLiteral("(UTC"))) {
    return z.label;
  }
  if (!abbr.isEmpty() && !abbr.startsWith(QStringLiteral("UTC"))) {
    return QString("%1 · %2 (%3)").arg(z.label, abbr, utc_off);
  }
  return QString("%1 (%2)").arg(z.label, utc_off);
}

std::optional<int> ParseMonthName(const QString& token) {
  const QString lower = token.trimmed().toLower();
  static constexpr std::array<const char*, 12> kShort = {
      "jan", "feb", "mar", "apr", "may", "jun",
      "jul", "aug", "sep", "oct", "nov", "dec"};
  static constexpr std::array<const char*, 12> kFull = {
      "january", "february", "march",     "april",   "may",      "june",
      "july",    "august",   "september", "october", "november", "december"};
  for (int i = 0; i < 12; ++i) {
    if (lower == QLatin1StringView(kShort[i]) ||
        lower == QLatin1StringView(kFull[i])) {
      return i + 1;
    }
  }
  if (lower == QLatin1StringView("sept")) return 9;
  return std::nullopt;
}

std::optional<QDate> ParseTargetDate(const QString& text, const QDate& ref,
                                     bool future_bias) {
  const QString s = text.trimmed();
  const QString lower = s.toLower();
  if (lower == QLatin1StringView("today")) return ref;
  if (lower == QLatin1StringView("tomorrow")) return ref.addDays(1);
  if (lower == QLatin1StringView("yesterday")) return ref.addDays(-1);

  static const QRegularExpression iso_re(
      QStringLiteral("^(\\d{4})-(\\d{1,2})-(\\d{1,2})$"));
  if (auto m = iso_re.match(s); m.hasMatch()) {
    QDate d(m.captured(1).toInt(), m.captured(2).toInt(),
            m.captured(3).toInt());
    if (d.isValid()) return d;
    return std::nullopt;
  }

  static const QRegularExpression mdy_re(
      QStringLiteral("^([a-zA-Z]+)\\s+(\\d{1,2})(?:,?\\s*(\\d{4}))?$"));
  if (auto m = mdy_re.match(s); m.hasMatch()) {
    std::optional<int> month = ParseMonthName(m.captured(1));
    if (!month.has_value()) return std::nullopt;
    const int day = m.captured(2).toInt();
    if (!m.captured(3).isEmpty()) {
      QDate d(m.captured(3).toInt(), *month, day);
      return d.isValid() ? std::optional<QDate>(d) : std::nullopt;
    }
    int year = ref.year();
    if (*month == 2 && day == 29) {
      for (int step = 0; step <= 8; ++step) {
        const int cand_year = future_bias ? (year + step) : (year - step);
        QDate d(cand_year, 2, 29);
        if (d.isValid() &&
            ((future_bias && d >= ref) || (!future_bias && d <= ref))) {
          return d;
        }
      }
      return std::nullopt;
    }
    QDate d(year, *month, day);
    if (!d.isValid()) return std::nullopt;
    if (future_bias && d < ref) {
      d = QDate(year + 1, *month, day);
    } else if (!future_bias && d > ref) {
      d = QDate(year - 1, *month, day);
    }
    return d.isValid() ? std::optional<QDate>(d) : std::nullopt;
  }

  return std::nullopt;
}

std::optional<TimeDateAnswer> TryUnixTimestamp(const QString& trimmed,
                                               int64_t now_epoch) {
  const QString lower = trimmed.toLower();
  if (lower == QLatin1StringView("unix") ||
      lower == QLatin1StringView("epoch") ||
      lower == QLatin1StringView("timestamp")) {
    const QDateTime utc =
        QDateTime::fromSecsSinceEpoch(now_epoch, QTimeZone::utc());
    const QDateTime local =
        QDateTime::fromSecsSinceEpoch(now_epoch, QTimeZone::systemTimeZone());
    if (!utc.isValid() || !local.isValid()) return std::nullopt;
    const QString sec_str = QString::number(now_epoch);
    return TimeDateAnswer{
        sec_str,
        QString("Unix epoch (seconds) · %1 UTC · %2 Local")
            .arg(utc.toString(QStringLiteral("yyyy-MM-dd HH:mm:ss")),
                 local.toString(QStringLiteral("HH:mm:ss"))),
        sec_str};
  }

  int64_t raw_val = 0;
  bool is_ms = false;
  bool matched = false;

  static const QRegularExpression kw_ts_re(
      QStringLiteral("^(?:unix|epoch|timestamp|ts)\\s+(-?\\d{1,16})$"),
      QRegularExpression::CaseInsensitiveOption);
  if (auto m = kw_ts_re.match(trimmed); m.hasMatch()) {
    bool ok = false;
    raw_val = m.captured(1).toLongLong(&ok);
    if (ok) {
      matched = true;
      is_ms = std::abs(raw_val) >= 100000000000LL;
    }
  } else {
    static const QRegularExpression bare_10_re(QStringLiteral("^(\\d{10})$"));
    if (auto m2 = bare_10_re.match(trimmed); m2.hasMatch()) {
      bool ok = false;
      raw_val = m2.captured(1).toLongLong(&ok);
      if (ok && raw_val >= 1000000000LL && raw_val <= 2200000000LL) {
        matched = true;
      }
    }
  }

  if (!matched) return std::nullopt;

  const int64_t secs = is_ms ? (raw_val / 1000) : raw_val;
  const QDateTime utc = QDateTime::fromSecsSinceEpoch(secs, QTimeZone::utc());
  const QDateTime local =
      QDateTime::fromSecsSinceEpoch(secs, QTimeZone::systemTimeZone());
  if (!utc.isValid() || !local.isValid()) return std::nullopt;

  const QString iso = utc.toString(QStringLiteral("yyyy-MM-ddTHH:mm:ss'Z'"));
  const QString title = QLocale::c().toString(
      local, QStringLiteral("ddd, MMM d, yyyy h:mm:ss AP"));
  const QString sub =
      QString("%1%2 · %3")
          .arg(iso, is_ms ? QStringLiteral(" (ms)") : QString(),
               QString("Local %1").arg(local.timeZoneAbbreviation()));
  return TimeDateAnswer{title, sub, iso};
}

std::optional<TimeDateAnswer> TryDateMath(const QString& trimmed,
                                          int64_t now_epoch) {
  auto local_today = [now_epoch]() {
    return QDateTime::fromSecsSinceEpoch(now_epoch,
                                         QTimeZone::systemTimeZone())
        .date();
  };
  const QString lower = trimmed.toLower();

  auto format_date_answer = [](const QDate& d, const QString& prefix) {
    const QString pretty =
        QLocale::c().toString(d, QStringLiteral("ddd, MMM d, yyyy"));
    const QString iso = d.toString(Qt::ISODate);
    const QString sub = prefix.isEmpty() ? QString("%1 · Day %2 of %3")
                                               .arg(iso)
                                               .arg(d.dayOfYear())
                                               .arg(d.year())
                                         : QString("%1 · %2").arg(prefix, iso);
    return TimeDateAnswer{pretty, sub, iso};
  };

  if (lower == QLatin1StringView("today")) {
    return format_date_answer(local_today(), QString());
  }
  if (lower == QLatin1StringView("tomorrow")) {
    return format_date_answer(local_today().addDays(1),
                              QStringLiteral("Tomorrow"));
  }
  if (lower == QLatin1StringView("yesterday")) {
    return format_date_answer(local_today().addDays(-1),
                              QStringLiteral("Yesterday"));
  }

  static const QRegularExpression offset_re(
      QStringLiteral(
          "^(?:(in)\\s+)?(\\d{1,5})\\s+(day|days|week|weeks|month|months|year|"
          "years)(?:\\s+(from\\s+now|ago))?$"),
      QRegularExpression::CaseInsensitiveOption);
  if (auto m = offset_re.match(trimmed); m.hasMatch()) {
    const bool has_in = !m.captured(1).isEmpty();
    const QString tail = m.captured(4).toLower();
    if (!has_in && tail.isEmpty()) {
      return std::nullopt;
    }
    if (has_in && tail == QLatin1StringView("ago")) {
      return std::nullopt;
    }
    const QDate today = local_today();
    const int sign = (tail == QLatin1StringView("ago")) ? -1 : 1;
    const int n = m.captured(2).toInt();
    const QString unit = m.captured(3).toLower();
    QDate target = today;
    if (unit.startsWith(u'd')) {
      target = today.addDays(static_cast<qint64>(sign) * n);
    } else if (unit.startsWith(u'w')) {
      target = today.addDays(static_cast<qint64>(sign) * n * 7);
    } else if (unit.startsWith(u'm')) {
      if (n > 1200) return std::nullopt;
      target = today.addMonths(sign * n);
    } else if (unit.startsWith(u'y')) {
      if (n > 1000) return std::nullopt;
      target = today.addYears(sign * n);
    }
    if (!target.isValid()) return std::nullopt;
    return format_date_answer(target, trimmed);
  }

  static const QRegularExpression until_since_re(
      QStringLiteral("^days\\s+(until|since)\\s+(.+)$"),
      QRegularExpression::CaseInsensitiveOption);
  if (auto m = until_since_re.match(trimmed); m.hasMatch()) {
    const QDate today = local_today();
    const bool is_until = m.captured(1).compare(QLatin1StringView("until"),
                                                Qt::CaseInsensitive) == 0;
    std::optional<QDate> target =
        ParseTargetDate(m.captured(2), today, is_until);
    if (!target.has_value()) return std::nullopt;

    const qint64 diff =
        is_until ? today.daysTo(*target) : target->daysTo(today);
    const QString num = QString::number(diff);
    const QString unit =
        (std::abs(diff) == 1) ? QStringLiteral("day") : QStringLiteral("days");
    return TimeDateAnswer{
        QString("%1 %2").arg(num, unit),
        QString("%1 %2 (%3)")
            .arg(is_until ? QStringLiteral("Until") : QStringLiteral("Since"),
                 QLocale::c().toString(*target, QStringLiteral("MMM d, yyyy")),
                 target->toString(Qt::ISODate)),
        num};
  }

  return std::nullopt;
}

std::optional<TimeDateAnswer> TryCurrentTimeInZone(const QString& trimmed,
                                                   int64_t now_epoch) {
  static const QRegularExpression time_in_re(
      QStringLiteral(
          "^(?:what(?:'s|s)?\\s+(?:is\\s+)?the\\s+time|"
          "what\\s+time\\s+is\\s+it|"
          "(?:current|local)\\s+time|"
          "time|now)"
          "\\s+(?:(?:in|at)\\s+)?(.+?)\\s*\\??$"),
      QRegularExpression::CaseInsensitiveOption);
  auto m = time_in_re.match(trimmed);
  if (!m.hasMatch()) return std::nullopt;

  std::optional<ResolvedZone> zone = ResolveZone(m.captured(1));
  if (!zone.has_value()) return std::nullopt;

  const QDateTime dt = QDateTime::fromSecsSinceEpoch(now_epoch, zone->tz);
  if (!dt.isValid()) return std::nullopt;

  const QString time_str =
      QLocale::c().toString(dt.time(), QStringLiteral("h:mm AP"));
  const QString date_str =
      QLocale::c().toString(dt.date(), QStringLiteral("ddd, MMM d"));
  const QString title = QString("%1 · %2").arg(time_str, date_str);
  const QString sub = FormatZoneSuffix(dt, *zone);
  return TimeDateAnswer{title, sub, time_str};
}

std::optional<TimeDateAnswer> TryTimeConversion(const QString& trimmed,
                                                int64_t now_epoch) {
  static const QRegularExpression time_head_re(
      QStringLiteral("^(\\d{1,2})(?::(\\d{2}))?\\s*(am|pm)?\\s+(.+?)\\s*\\??$"),
      QRegularExpression::CaseInsensitiveOption);
  auto m = time_head_re.match(trimmed);
  if (!m.hasMatch()) return std::nullopt;

  int hour = m.captured(1).toInt();
  const int minute = m.captured(2).isEmpty() ? 0 : m.captured(2).toInt();
  const QString ampm = m.captured(3).toLower();
  if (minute < 0 || minute > 59) return std::nullopt;

  if (!ampm.isEmpty()) {
    if (hour < 1 || hour > 12) return std::nullopt;
    if (ampm == QLatin1StringView("pm") && hour != 12) hour += 12;
    if (ampm == QLatin1StringView("am") && hour == 12) hour = 0;
  } else {
    if (hour < 0 || hour > 23) return std::nullopt;
  }

  const QString remainder = m.captured(4);
  static const QRegularExpression sep_re(
      QStringLiteral("\\s+(?:in|to)\\s+"),
      QRegularExpression::CaseInsensitiveOption);

  std::optional<ResolvedZone> src;
  std::optional<ResolvedZone> dst;
  qsizetype offset = 0;
  while (true) {
    QRegularExpressionMatch sm = sep_re.match(remainder, offset);
    if (!sm.hasMatch()) break;
    const QString left = remainder.left(sm.capturedStart()).trimmed();
    const QString right = remainder.mid(sm.capturedEnd()).trimmed();
    auto cand_src = ResolveZone(left);
    auto cand_dst = ResolveZone(right);
    if (cand_src.has_value() && cand_dst.has_value()) {
      src = std::move(cand_src);
      dst = std::move(cand_dst);
      break;
    }
    offset = sm.capturedStart() + 1;
  }
  if (!src.has_value() || !dst.has_value()) return std::nullopt;

  const QDate src_today =
      QDateTime::fromSecsSinceEpoch(now_epoch, src->tz).date();
  const QDateTime src_dt(src_today, QTime(hour, minute, 0), src->tz);
  if (!src_dt.isValid()) return std::nullopt;

  const QDateTime dst_dt = src_dt.toTimeZone(dst->tz);
  const QString dst_time =
      QLocale::c().toString(dst_dt.time(), QStringLiteral("h:mm AP"));
  const QString src_time =
      QLocale::c().toString(src_dt.time(), QStringLiteral("h:mm AP"));

  const qint64 day_delta = src_dt.date().daysTo(dst_dt.date());
  QString day_note;
  if (day_delta == 1) {
    day_note = QStringLiteral(" (+1 day)");
  } else if (day_delta == -1) {
    day_note = QStringLiteral(" (-1 day)");
  } else if (day_delta != 0) {
    day_note = QString(" (%1%2 days)")
                   .arg(day_delta > 0 ? QStringLiteral("+") : QString())
                   .arg(day_delta);
  }

  const QString title = QString("%1 %2%3").arg(dst_time, dst->label, day_note);
  const QString sub =
      QString("%1 %2 → %3")
          .arg(src_time, src->label, FormatZoneSuffix(dst_dt, *dst));
  return TimeDateAnswer{title, sub, dst_time};
}

}  // namespace

std::optional<TimeDateAnswer> EvaluateTimeDate(QStringView query,
                                               int64_t now_epoch) {
  const QString trimmed = query.trimmed().toString();
  if (trimmed.isEmpty() || trimmed.size() > 128) return std::nullopt;

  if (auto ts = TryUnixTimestamp(trimmed, now_epoch)) {
    return ts;
  }
  if (auto dm = TryDateMath(trimmed, now_epoch)) {
    return dm;
  }
  if (auto conv = TryTimeConversion(trimmed, now_epoch)) {
    return conv;
  }
  if (auto cur = TryCurrentTimeInZone(trimmed, now_epoch)) {
    return cur;
  }
  return std::nullopt;
}

}  // namespace launchy
