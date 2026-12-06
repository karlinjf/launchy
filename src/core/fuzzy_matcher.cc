#include "core/fuzzy_matcher.h"

#include <QChar>
#include <QString>
#include <QStringList>
#include <algorithm>
#include <limits>
#include <vector>

namespace launchy {
namespace {

constexpr int kNegInf = std::numeric_limits<int>::min() / 4;
constexpr qsizetype kMaxQueryChars = 128;
constexpr qsizetype kMaxQueryTokens = 8;
constexpr qsizetype kMaxDpCandidateChars = 512;
constexpr size_t kMaxDpCells = 65536;

int StartOffsetPenalty(qsizetype idx) {
  if (idx <= 0) {
    return 0;
  }
  const int linear = std::min<int>(static_cast<int>(idx) * 2, 40);
  const int tail =
      std::min<int>(std::max<int>(0, static_cast<int>(idx) - 20) / 8, 40);
  return linear + tail;
}

int CandidateLengthPenalty(qsizetype extra_chars) {
  if (extra_chars <= 0) {
    return 0;
  }
  const int base = std::min<int>(static_cast<int>(extra_chars), 40);
  const int tail = std::min<int>(
      std::max<int>(0, static_cast<int>(extra_chars) - 40) / 16, 20);
  return base + tail;
}

bool IsWordSeparator(QChar ch) {
  return ch == u' ' || ch == u'-' || ch == u'_' || ch == u'/' || ch == u'.' ||
         ch == u':';
}

bool IsWordBoundary(QStringView text, qsizetype idx) {
  if (idx == 0) {
    return true;
  }
  const QChar prev = text[idx - 1];
  const QChar curr = text[idx];
  if (IsWordSeparator(prev) && !IsWordSeparator(curr)) {
    return true;
  }
  // CamelCase transition (e.g., "SystemMonitor" -> 'M').
  return prev.isLower() && curr.isUpper();
}

// Builds a per-code-unit lowercase string of identical UTF-16 length to |s|.
QString LowerPerChar(QStringView s) {
  QString out;
  out.resize(s.size());
  for (qsizetype i = 0; i < s.size(); ++i) {
    out[i] = s[i].toLower();
  }
  return out;
}

std::optional<FuzzyMatch> MatchSubstringLinear(QStringView tok,
                                               QStringView candidate) {
  if (tok.isEmpty() || tok.size() > candidate.size()) {
    return std::nullopt;
  }
  qsizetype from = 0;
  while (from <= candidate.size() - tok.size()) {
    const qsizetype idx = candidate.indexOf(tok, from, Qt::CaseInsensitive);
    if (idx < 0) {
      return std::nullopt;
    }
    const bool splits_start = idx > 0 && candidate[idx].isLowSurrogate() &&
                              candidate[idx - 1].isHighSurrogate();
    const qsizetype end = idx + tok.size();
    const bool splits_end = end < candidate.size() &&
                            candidate[end - 1].isHighSurrogate() &&
                            candidate[end].isLowSurrogate();
    if (splits_start || splits_end) {
      from = idx + 1;
      continue;
    }
    QList<int> positions;
    positions.reserve(tok.size());
    for (qsizetype k = 0; k < tok.size(); ++k) {
      positions.append(static_cast<int>(idx + k));
    }
    int score = static_cast<int>(tok.size()) * 16;
    if (idx == 0) {
      score += 18;
    } else {
      score -= StartOffsetPenalty(idx);
    }
    if (IsWordBoundary(candidate, idx)) {
      score += 24;
    }
    score -= CandidateLengthPenalty(candidate.size() - tok.size());
    if (idx == 0 && tok.size() == candidate.size()) {
      score += 50;
    }
    return FuzzyMatch{score, std::move(positions)};
  }
  return std::nullopt;
}

// Optimal O(n * m) fzf/fzy-style DP subsequence alignment returning raw score
// (without global candidate-length penalty).
std::optional<FuzzyMatch> MatchSubsequenceDp(
    const QString& q_orig, const QString& q_lower, QStringView candidate,
    const QString& cand_lower, const std::vector<bool>& boundary) {
  const qsizetype q_len = q_lower.size();
  const qsizetype m_len = cand_lower.size();
  if (q_len == 0 || q_len > m_len) {
    return std::nullopt;
  }

  const size_t n = static_cast<size_t>(q_len);
  const size_t m = static_cast<size_t>(m_len);
  if (q_len > kMaxQueryChars || m_len > kMaxDpCandidateChars ||
      n * m > kMaxDpCells) {
    return MatchSubstringLinear(q_orig, candidate);
  }

  // Quick subsequence pre-check before allocating DP tables.
  qsizetype qi = 0;
  for (qsizetype ci = 0; ci < m_len && qi < q_len; ++ci) {
    if (cand_lower[ci] == q_lower[qi]) {
      ++qi;
    }
  }
  if (qi != q_len) {
    return std::nullopt;
  }

  std::vector<int> d(n * m, kNegInf);
  std::vector<int> best(n * m, kNegInf);
  std::vector<int> best_idx(n * m, -1);
  std::vector<int> prev_match(n * m, -1);

  for (size_t i = 0; i < n; ++i) {
    int running_best = kNegInf;
    int running_best_idx = -1;
    const QChar qc_lower = q_lower[static_cast<qsizetype>(i)];
    const QChar qc_orig = q_orig[static_cast<qsizetype>(i)];
    const bool q_is_low = qc_lower.isLowSurrogate();
    const bool q_paired_low =
        q_is_low && i > 0 &&
        q_lower[static_cast<qsizetype>(i - 1)].isHighSurrogate();

    for (size_t j = 0; j < m; ++j) {
      if (cand_lower[static_cast<qsizetype>(j)] == qc_lower) {
        const bool cand_paired_low =
            q_is_low && j > 0 &&
            cand_lower[static_cast<qsizetype>(j - 1)].isHighSurrogate();
        if (q_is_low && !q_paired_low && cand_paired_low) {
          // Do not match an unpaired query low surrogate into a paired astral
          // character.
        } else {
          int char_score = 10;
          if (candidate[static_cast<qsizetype>(j)] == qc_orig) {
            char_score += 2;  // Exact case bonus.
          }
          if (boundary[j]) {
            char_score += 24;
          }
          if (j == 0 && i == 0) {
            char_score += 18;  // Start-of-string prefix bonus.
          }

          if (i == 0) {
            d[j] = char_score - StartOffsetPenalty(static_cast<qsizetype>(j));
          } else if (j > 0) {
            const int diag = d[(i - 1) * m + (j - 1)];
            if (q_paired_low) {
              // Low surrogate must stay consecutively paired with its high
              // surrogate.
              if (cand_paired_low && diag > kNegInf / 2) {
                d[i * m + j] = diag + char_score + 26;
                prev_match[i * m + j] = static_cast<int>(j - 1);
              }
            } else {
              const int prev_best = best[(i - 1) * m + (j - 1)];
              const int consec_score =
                  (diag > kNegInf / 2) ? diag + char_score + 26 : kNegInf;
              const int gap_score = (prev_best > kNegInf / 2)
                                        ? prev_best + char_score - 3
                                        : kNegInf;

              if (consec_score >= gap_score) {
                d[i * m + j] = consec_score;
                prev_match[i * m + j] = static_cast<int>(j - 1);
              } else {
                d[i * m + j] = gap_score;
                prev_match[i * m + j] = best_idx[(i - 1) * m + (j - 1)];
              }
            }
          }
        }
      }

      if (d[i * m + j] > kNegInf / 2 && d[i * m + j] >= running_best) {
        running_best = d[i * m + j];
        running_best_idx = static_cast<int>(j);
      }
      best[i * m + j] = running_best;
      best_idx[i * m + j] = running_best_idx;
    }

    if (running_best_idx == -1) {
      return std::nullopt;
    }
  }

  int final_score = kNegInf;
  int end_pos = -1;
  for (size_t j = 0; j < m; ++j) {
    if (d[(n - 1) * m + j] > final_score) {
      final_score = d[(n - 1) * m + j];
      end_pos = static_cast<int>(j);
    }
  }
  if (end_pos < 0) {
    return std::nullopt;
  }

  QList<int> positions(q_len, 0);
  int cur = end_pos;
  for (int i = static_cast<int>(n) - 1; i >= 0; --i) {
    if (cur < 0) {
      return std::nullopt;
    }
    positions[i] = cur;
    cur = prev_match[static_cast<size_t>(i) * m + static_cast<size_t>(cur)];
  }

  return FuzzyMatch{final_score, std::move(positions)};
}

// High-precision 1-edit Damerau-Levenshtein fallback anchored at word
// boundaries: adjacent transposition (n >= 4), single substitution (n >= 5), or
// accidental extra letter (n >= 5). Returns raw score without candidate-length
// penalty.
std::optional<FuzzyMatch> MatchTypoAtWordBoundary(
    const QString& q_lower, const QString& cand_lower,
    const std::vector<bool>& boundary) {
  const qsizetype n = q_lower.size();
  const qsizetype m = cand_lower.size();
  if (n < 4 || n > 64) {
    return std::nullopt;
  }

  std::optional<FuzzyMatch> best_typo;

  auto consider = [&](int raw_score, QList<int> pos) {
    if (!best_typo.has_value() || raw_score > best_typo->score) {
      best_typo = FuzzyMatch{raw_score, std::move(pos)};
    }
  };

  for (qsizetype start = 0; start < m; ++start) {
    if (!boundary[static_cast<size_t>(start)]) {
      continue;
    }
    const qsizetype rem = m - start;
    const int pos_bonus =
        (start == 0) ? 18 : -StartOffsetPenalty(start);

    // Case A: Adjacent transposition (e.g. "friefox" -> "Firefox", n >= 4).
    if (rem >= n) {
      qsizetype k = 0;
      while (k < n && q_lower[k] == cand_lower[start + k]) {
        ++k;
      }
      if (k + 1 < n && q_lower[k] == cand_lower[start + k + 1] &&
          q_lower[k + 1] == cand_lower[start + k] &&
          (q_lower[k].isLetter() || q_lower[k + 1].isLetter())) {
        bool rest_ok = true;
        for (qsizetype t = k + 2; t < n; ++t) {
          if (q_lower[t] != cand_lower[start + t]) {
            rest_ok = false;
            break;
          }
        }
        if (rest_ok) {
          QList<int> pos;
          pos.reserve(n);
          for (qsizetype t = 0; t < n; ++t) {
            pos.append(static_cast<int>(start + t));
          }
          consider(static_cast<int>(n) * 24 + pos_bonus - 50, std::move(pos));
        }
      }
    }

    // Case B: Single substitution (e.g. "firefix" -> "Firefox", n >= 5).
    if (n >= 5 && rem >= n) {
      qsizetype mismatch_idx = -1;
      int mismatches = 0;
      for (qsizetype t = 0; t < n; ++t) {
        if (q_lower[t] != cand_lower[start + t]) {
          mismatch_idx = t;
          ++mismatches;
          if (mismatches > 1) break;
        }
      }
      if (mismatches == 1 && mismatch_idx >= 0 &&
          q_lower[mismatch_idx].isLetter() &&
          cand_lower[start + mismatch_idx].isLetter() &&
          (mismatch_idx > 0 || n >= 6)) {
        QList<int> pos;
        pos.reserve(n - 1);
        for (qsizetype t = 0; t < n; ++t) {
          if (t != mismatch_idx) {
            pos.append(static_cast<int>(start + t));
          }
        }
        consider(static_cast<int>(n - 1) * 24 + pos_bonus - 65, std::move(pos));
      }
    }

    // Case C: Single accidental extra letter in query (e.g. "fiirefox" ->
    // "Firefox", "firefoxx" -> "Firefox", n >= 5).
    if (n >= 5 && rem >= n - 1) {
      qsizetype k = 0;
      while (k < n - 1 && q_lower[k] == cand_lower[start + k]) {
        ++k;
      }
      if (q_lower[k].isLetter()) {
        bool rest_ok = true;
        for (qsizetype t = k + 1; t < n; ++t) {
          if (q_lower[t] != cand_lower[start + t - 1]) {
            rest_ok = false;
            break;
          }
        }
        if (rest_ok) {
          QList<int> pos;
          pos.reserve(n - 1);
          for (qsizetype t = 0; t < n - 1; ++t) {
            pos.append(static_cast<int>(start + t));
          }
          consider(static_cast<int>(n - 1) * 24 + pos_bonus - 65,
                   std::move(pos));
        }
      }
    }
  }

  return best_typo;
}

struct TokenMatch {
  FuzzyMatch match;
  bool is_typo = false;
};

std::optional<TokenMatch> MatchSingleToken(const QString& tok_orig,
                                           const QString& tok_lower,
                                           QStringView candidate,
                                           const QString& cand_lower,
                                           const std::vector<bool>& boundary) {
  if (auto exact = MatchSubsequenceDp(tok_orig, tok_lower, candidate,
                                      cand_lower, boundary)) {
    return TokenMatch{std::move(*exact), false};
  }
  if (auto typo = MatchTypoAtWordBoundary(tok_lower, cand_lower, boundary)) {
    return TokenMatch{std::move(*typo), true};
  }
  return std::nullopt;
}

FuzzyMatch FinalizeExactDp(FuzzyMatch raw, qsizetype n, qsizetype m) {
  raw.score -= CandidateLengthPenalty(m - n);
  if (n == m && !raw.positions.isEmpty() && raw.positions.first() == 0) {
    raw.score += 50;
  }
  return raw;
}

}  // namespace

std::optional<FuzzyMatch> FuzzyMatchString(QStringView query,
                                           QStringView candidate) {
  if (query.isEmpty()) {
    return FuzzyMatch{0, {}};
  }
  if (query.size() > kMaxQueryChars || candidate.isEmpty()) {
    return std::nullopt;
  }

  QStringList raw_tokens;
  const QString q_str = query.toString();
  qsizetype tok_start = -1;
  for (qsizetype i = 0; i <= q_str.size(); ++i) {
    const bool at_end = (i == q_str.size());
    const bool is_ws = at_end || q_str[i].isSpace();
    if (!is_ws && tok_start < 0) {
      tok_start = i;
    } else if (is_ws && tok_start >= 0) {
      raw_tokens.append(q_str.mid(tok_start, i - tok_start));
      if (raw_tokens.size() > kMaxQueryTokens) {
        return std::nullopt;
      }
      tok_start = -1;
    }
  }

  if (raw_tokens.isEmpty()) {
    return FuzzyMatch{0, {}};
  }

  const qsizetype m = candidate.size();
  if (m > kMaxDpCandidateChars) {
    if (raw_tokens.size() == 1) {
      return MatchSubstringLinear(raw_tokens[0], candidate);
    }
    QList<int> merged_positions;
    int sum_score = 0;
    bool in_order = true;
    int prev_start = -1;
    for (const QString& tok : raw_tokens) {
      auto tm = MatchSubstringLinear(tok, candidate);
      if (!tm.has_value() || tm->positions.isEmpty()) {
        return std::nullopt;
      }
      if (tm->positions.first() < prev_start) {
        in_order = false;
      }
      prev_start = tm->positions.first();
      sum_score += tm->score;
      for (int p : tm->positions) {
        merged_positions.append(p);
      }
    }
    std::sort(merged_positions.begin(), merged_positions.end());
    merged_positions.erase(
        std::unique(merged_positions.begin(), merged_positions.end()),
        merged_positions.end());
    return FuzzyMatch{sum_score - (in_order ? 5 : 20),
                      std::move(merged_positions)};
  }

  const QString cand_lower = LowerPerChar(candidate);
  std::vector<bool> boundary(static_cast<size_t>(m), false);
  for (qsizetype j = 0; j < m; ++j) {
    boundary[static_cast<size_t>(j)] = IsWordBoundary(candidate, j);
  }

  if (raw_tokens.size() == 1) {
    const QString& tok = raw_tokens[0];
    const QString tok_lower = LowerPerChar(tok);
    std::optional<TokenMatch> tm =
        MatchSingleToken(tok, tok_lower, candidate, cand_lower, boundary);
    if (!tm.has_value()) {
      return std::nullopt;
    }
    if (!tm->is_typo) {
      return FinalizeExactDp(std::move(tm->match), tok.size(), m);
    }
    tm->match.score -=
        CandidateLengthPenalty(m - tm->match.positions.size());
    return tm->match;
  }

  // Multi-word query: compare exact in-order DP on concatenated tokens vs
  // independent per-token matching (supports out-of-order words & typos).
  std::optional<FuzzyMatch> best_result;

  const QString joined_orig = raw_tokens.join(QString());
  const QString joined_lower = LowerPerChar(joined_orig);
  if (auto joined_dp = MatchSubsequenceDp(joined_orig, joined_lower, candidate,
                                          cand_lower, boundary)) {
    best_result =
        FinalizeExactDp(std::move(*joined_dp), joined_lower.size(), m);
  }

  QList<int> merged_positions;
  int sum_raw = 0;
  bool all_matched = true;
  bool in_order = true;
  int prev_start = -1;

  for (const QString& tok : raw_tokens) {
    const QString tok_lower = LowerPerChar(tok);
    std::optional<TokenMatch> tm =
        MatchSingleToken(tok, tok_lower, candidate, cand_lower, boundary);
    if (!tm.has_value() || tm->match.positions.isEmpty()) {
      all_matched = false;
      break;
    }
    const int cur_start = tm->match.positions.first();
    if (cur_start < prev_start) {
      in_order = false;
    }
    prev_start = cur_start;
    sum_raw += tm->match.score;
    for (int p : tm->match.positions) {
      merged_positions.append(p);
    }
  }

  if (all_matched) {
    std::sort(merged_positions.begin(), merged_positions.end());
    merged_positions.erase(
        std::unique(merged_positions.begin(), merged_positions.end()),
        merged_positions.end());

    const int len_pen = CandidateLengthPenalty(m - merged_positions.size());
    int token_score = sum_raw - len_pen - (in_order ? 5 : 20);
    if (!best_result.has_value() || token_score > best_result->score) {
      best_result = FuzzyMatch{token_score, std::move(merged_positions)};
    }
  }

  return best_result;
}

}  // namespace launchy
