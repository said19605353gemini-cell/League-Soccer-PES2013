#include "pes13_cards.hpp"

#include <algorithm>
#include <cctype>
#include <sstream>

namespace {

constexpr std::array<Pes13CardMeta, kSkillCardCount> kSkillCardTable = {{
    {"S01", "pes13_card_s01_name", "pes13_card_s01_desc"},
    {"S02", "pes13_card_s02_name", "pes13_card_s02_desc"},
    {"S03", "pes13_card_s03_name", "pes13_card_s03_desc"},
    {"S04", "pes13_card_s04_name", "pes13_card_s04_desc"},
    {"S05", "pes13_card_s05_name", "pes13_card_s05_desc"},
    {"S06", "pes13_card_s06_name", "pes13_card_s06_desc"},
    {"S07", "pes13_card_s07_name", "pes13_card_s07_desc"},
    {"S08", "pes13_card_s08_name", "pes13_card_s08_desc"},
    {"S09", "pes13_card_s09_name", "pes13_card_s09_desc"},
    {"S10", "pes13_card_s10_name", "pes13_card_s10_desc"},
    {"S11", "pes13_card_s11_name", "pes13_card_s11_desc"},
    {"S12", "pes13_card_s12_name", "pes13_card_s12_desc"},
    {"S13", "pes13_card_s13_name", "pes13_card_s13_desc"},
    {"S14", "pes13_card_s14_name", "pes13_card_s14_desc"},
    {"S15", "pes13_card_s15_name", "pes13_card_s15_desc"},
    {"S16", "pes13_card_s16_name", "pes13_card_s16_desc"},
    {"S17", "pes13_card_s17_name", "pes13_card_s17_desc"},
    {"S18", "pes13_card_s18_name", "pes13_card_s18_desc"},
    {"S19", "pes13_card_s19_name", "pes13_card_s19_desc"},
    {"S20", "pes13_card_s20_name", "pes13_card_s20_desc"},
    {"S21", "pes13_card_s21_name", "pes13_card_s21_desc"},
}};

constexpr std::array<Pes13CardMeta, kPlayingStyleCardCount> kPlayingStyleTable = {{
    {"P01", "pes13_card_p01_name", "pes13_card_p01_desc"},
    {"P02", "pes13_card_p02_name", "pes13_card_p02_desc"},
    {"P03", "pes13_card_p03_name", "pes13_card_p03_desc"},
    {"P04", "pes13_card_p04_name", "pes13_card_p04_desc"},
    {"P05", "pes13_card_p05_name", "pes13_card_p05_desc"},
    {"P06", "pes13_card_p06_name", "pes13_card_p06_desc"},
    {"P07", "pes13_card_p07_name", "pes13_card_p07_desc"},
    {"P08", "pes13_card_p08_name", "pes13_card_p08_desc"},
    {"P09", "pes13_card_p09_name", "pes13_card_p09_desc"},
    {"P10", "pes13_card_p10_name", "pes13_card_p10_desc"},
    {"P11", "pes13_card_p11_name", "pes13_card_p11_desc"},
    {"P12", "pes13_card_p12_name", "pes13_card_p12_desc"},
    {"P13", "pes13_card_p13_name", "pes13_card_p13_desc"},
    {"P14", "pes13_card_p14_name", "pes13_card_p14_desc"},
    {"P15", "pes13_card_p15_name", "pes13_card_p15_desc"},
    {"P16", "pes13_card_p16_name", "pes13_card_p16_desc"},
    {"P17", "pes13_card_p17_name", "pes13_card_p17_desc"},
    {"P18", "pes13_card_p18_name", "pes13_card_p18_desc"},
}};

std::string NormalizeToken(const std::string& raw) {
  std::string out;
  out.reserve(raw.size());
  for (unsigned char ch : raw) {
    if (!std::isspace(ch))
      out.push_back(static_cast<char>(std::toupper(ch)));
  }
  return out;
}

template <typename EnumT, size_t N>
uint32_t ParseCsvImpl(const std::string& csv, const std::array<Pes13CardMeta, N>& table,
                      bool (*parser)(const std::string&, EnumT&)) {
  (void)table;
  uint32_t mask = 0;
  std::stringstream ss(csv);
  std::string item;
  while (std::getline(ss, item, ',')) {
    EnumT val{};
    if (parser(item, val))
      mask |= (1u << static_cast<uint8_t>(val));
  }
  return mask;
}

}  // namespace

const Pes13CardMeta& GetSkillCardMeta(SkillCard card) {
  const int idx = std::clamp(static_cast<int>(card), 0, kSkillCardCount - 1);
  return kSkillCardTable[idx];
}

const Pes13CardMeta& GetPlayingStyleCardMeta(PlayingStyleCard style) {
  const int idx = std::clamp(static_cast<int>(style), 0, kPlayingStyleCardCount - 1);
  return kPlayingStyleTable[idx];
}

bool TryParseSkillCardCode(const std::string& token, SkillCard& outCard) {
  const std::string norm = NormalizeToken(token);
  for (int i = 0; i < kSkillCardCount; ++i) {
    if (norm == kSkillCardTable[i].code) {
      outCard = static_cast<SkillCard>(i);
      return true;
    }
  }
  return false;
}

bool TryParsePlayingStyleCode(const std::string& token, PlayingStyleCard& outStyle) {
  const std::string norm = NormalizeToken(token);
  for (int i = 0; i < kPlayingStyleCardCount; ++i) {
    if (norm == kPlayingStyleTable[i].code) {
      outStyle = static_cast<PlayingStyleCard>(i);
      return true;
    }
  }
  return false;
}

uint32_t ParseSkillCardMask(const std::string& csv) {
  return ParseCsvImpl<SkillCard, kSkillCardCount>(csv, kSkillCardTable, &TryParseSkillCardCode);
}

uint32_t ParsePlayingStyleMask(const std::string& csv) {
  return ParseCsvImpl<PlayingStyleCard, kPlayingStyleCardCount>(
      csv, kPlayingStyleTable, &TryParsePlayingStyleCode);
}

std::vector<SkillCard> SkillCardsFromMask(uint32_t mask) {
  std::vector<SkillCard> out;
  for (int i = 0; i < kSkillCardCount; ++i) {
    if (mask & (1u << i))
      out.push_back(static_cast<SkillCard>(i));
  }
  return out;
}

std::vector<PlayingStyleCard> PlayingStylesFromMask(uint32_t mask) {
  std::vector<PlayingStyleCard> out;
  for (int i = 0; i < kPlayingStyleCardCount; ++i) {
    if (mask & (1u << i))
      out.push_back(static_cast<PlayingStyleCard>(i));
  }
  return out;
}

std::string FormatSkillCardMask(uint32_t mask) {
  std::string out;
  for (int i = 0; i < kSkillCardCount; ++i) {
    if (mask & (1u << i)) {
      if (!out.empty())
        out.push_back(',');
      out += kSkillCardTable[i].code;
    }
  }
  return out;
}

std::string FormatPlayingStyleMask(uint32_t mask) {
  std::string out;
  for (int i = 0; i < kPlayingStyleCardCount; ++i) {
    if (mask & (1u << i)) {
      if (!out.empty())
        out.push_back(',');
      out += kPlayingStyleTable[i].code;
    }
  }
  return out;
}
