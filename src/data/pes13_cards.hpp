#ifndef _HPP_DATA_PES13_CARDS
#define _HPP_DATA_PES13_CARDS

#include <array>
#include <cstdint>
#include <string>
#include <vector>

enum class SkillCard : uint8_t {
  S01_OneTouchPlay = 0,
  S02_OutsideCurve = 1,
  S03_LongThrow = 2,
  S04_SpeedMerchant = 3,
  S05_LongRangeDrive = 4,
  S06_ShoulderFeint = 5,
  S07_TurningSkills = 6,
  S08_FlipFlap = 7,
  S09_FlickingSkills = 8,
  S10_StepOnSkills = 9,
  S11_DeftTouch = 10,
  S12_SideStepping = 11,
  S13_KnuckleShot = 12,
  S14_JumpingVolley = 13,
  S15_ScissorKick = 14,
  S16_HeelFlick = 15,
  S17_SlidingTackle = 16,
  S18_SuperSub = 17,
  S19_GkOneOnOne = 18,
  S20_PenaltySaver = 19,
  S21_GkLongThrow = 20,
  Count = 21
};

enum class PlayingStyleCard : uint8_t {
  P01_ClassicNo10 = 0,
  P02_AnchorMan = 1,
  P03_Trickster = 2,
  P04_DartingRun = 3,
  P05_MazingRun = 4,
  P06_PinpointPass = 5,
  P07_EarlyCross = 6,
  P08_BoxToBox = 7,
  P09_IncisiveRun = 8,
  P10_LongRanger = 9,
  P11_Enforcer = 10,
  P12_GoalPoacher = 11,
  P13_DummyRunner = 12,
  P14_FreeRoaming = 13,
  P15_Talisman = 14,
  P16_FoxInTheBox = 15,
  P17_OffensiveFullback = 16,
  P18_TrackBack = 17,
  Count = 18
};

struct Pes13CardMeta {
  const char* code;
  const char* nameLocaleKey;
  const char* descLocaleKey;
};

constexpr int kSkillCardCount = static_cast<int>(SkillCard::Count);
constexpr int kPlayingStyleCardCount = static_cast<int>(PlayingStyleCard::Count);

const Pes13CardMeta& GetSkillCardMeta(SkillCard card);
const Pes13CardMeta& GetPlayingStyleCardMeta(PlayingStyleCard style);

bool TryParseSkillCardCode(const std::string& token, SkillCard& outCard);
bool TryParsePlayingStyleCode(const std::string& token, PlayingStyleCard& outStyle);

uint32_t ParseSkillCardMask(const std::string& csv);
uint32_t ParsePlayingStyleMask(const std::string& csv);

std::vector<SkillCard> SkillCardsFromMask(uint32_t mask);
std::vector<PlayingStyleCard> PlayingStylesFromMask(uint32_t mask);

std::string FormatSkillCardMask(uint32_t mask);
std::string FormatPlayingStyleMask(uint32_t mask);

inline uint32_t SkillBit(SkillCard card) {
  return 1u << static_cast<uint8_t>(card);
}

inline uint32_t PlayingStyleBit(PlayingStyleCard style) {
  return 1u << static_cast<uint8_t>(style);
}

#endif
