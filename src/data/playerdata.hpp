#ifndef _HPP_PLAYERDATA
#define _HPP_PLAYERDATA

#include "../gamedefines.hpp"
#include "../utils.hpp"
#include "base/properties.hpp"
#include "defines.hpp"
#include "pes13_cards.hpp"

enum e_PlayerCondition {
  e_PlayerCondition_Terrible = 0,  // ⬇️ Purple (-9%)
  e_PlayerCondition_Poor = 1,      // ↘️ Blue (-4%)
  e_PlayerCondition_Normal = 2,    // ➡️ Yellow (0%)
  e_PlayerCondition_Good = 3,      // ↗️ Orange (+4%)
  e_PlayerCondition_Top = 4        // ⬆️ Red (+9%)
};

class PlayerData {
public:
  PlayerData(int playerDatabaseID);
  // A player who is not in the database (a career's created footballer or
  // academy graduate): every stat comes from baseStat (0-1) and age.
  PlayerData(int playerDatabaseID, const std::string& firstName, const std::string& lastName,
             const std::string& role, float baseStat, int age);
  PlayerData();
  virtual ~PlayerData();

  std::string GetFirstName() const { return firstName; }
  std::string GetLastName() const { return lastName; }
  int GetDatabaseID() const { return databaseID; }
  const std::vector<e_PlayerRole>& GetRoles() const;
  std::string GetRoleName() const;

  float GetStat(const char* name);

  e_PlayerCondition GetCondition() const { return condition; }
  void SetCondition(e_PlayerCondition cond) { condition = cond; }
  void CalculateCondition(int matchSeed = 0);
  float GetConditionMultiplier() const;
  std::string GetConditionSymbol() const;
  Vector3 GetConditionColor() const;

  int GetSkinColor() { return skinColor; }
  std::string GetHairStyle() { return hairStyle; }
  std::string GetHairColor() { return hairColor; }
  float GetHeight() { return height; }

  uint32_t GetSkillCardMask() const { return skillCardMask; }
  uint32_t GetPlayingStyleMask() const { return playingStyleMask; }
  bool HasSkillCard(SkillCard card) const { return (skillCardMask & SkillBit(card)) != 0; }
  bool HasPlayingStyle(PlayingStyleCard style) const {
    return (playingStyleMask & PlayingStyleBit(style)) != 0;
  }
  std::vector<SkillCard> GetSkillCards() const { return SkillCardsFromMask(skillCardMask); }
  std::vector<PlayingStyleCard> GetPlayingStyles() const {
    return PlayingStylesFromMask(playingStyleMask);
  }
  void SetSkillCardMask(uint32_t mask) { skillCardMask = mask; }
  void SetPlayingStyleMask(uint32_t mask) { playingStyleMask = mask; }

protected:
  int databaseID;
  std::string firstName;
  std::string lastName;
  std::vector<e_PlayerRole> roles;

  Properties stats;
  e_PlayerCondition condition;

  int skinColor;
  std::string hairStyle;
  std::string hairColor;
  float height;
  uint32_t skillCardMask = 0;
  uint32_t playingStyleMask = 0;
};

#endif
