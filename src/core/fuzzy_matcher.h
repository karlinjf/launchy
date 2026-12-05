#ifndef LAUNCHY_CORE_FUZZY_MATCHER_H_
#define LAUNCHY_CORE_FUZZY_MATCHER_H_

#include <QList>
#include <QStringView>
#include <optional>

namespace launchy {

struct FuzzyMatch {
  int score = 0;
  QList<int> positions;
};

// Matches |query| against |candidate| (Unicode case-insensitive), supporting
// optimal DP subsequence scoring, out-of-order multi-word tokens, and 1-edit
// word-boundary typo/transposition tolerance. Returns score and sorted unique
// UTF-16 character indices for highlighting.
std::optional<FuzzyMatch> FuzzyMatchString(QStringView query,
                                           QStringView candidate);

}  // namespace launchy

#endif  // LAUNCHY_CORE_FUZZY_MATCHER_H_
