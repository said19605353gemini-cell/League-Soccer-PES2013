#ifndef _HPP_MATCHDATA
#define _HPP_MATCHDATA

#include <algorithm>
#include <array>
#include <cmath>
#include <memory>
#include <string>
#include <vector>

#include "../gamedefines.hpp"
#include "defines.hpp"
#include "teamdata.hpp"

struct ShotEvent {
  int teamID = 0;
  float posX = 0.0f;  // pitch coordinates (-55..55)
  float posY = 0.0f;  // pitch coordinates (-36..36)
  float xG = 0.05f;
  bool onTarget = false;
  bool isGoal = false;
  int minute = 0;
};

class MatchData {
public:
  MatchData(int team1DatabaseID, int team2DatabaseID,
            std::unique_ptr<TeamData> preTeam1 = nullptr,
            std::unique_ptr<TeamData> preTeam2 = nullptr);
  virtual ~MatchData() = default;

  TeamData* GetTeamData(int id) { return teamData[id].get(); }
  int GetGoalCount(int id) { return goalCount[id]; }
  void SetGoalCount(int id, int amount) { goalCount[id] = amount; }
  void AddPossessionTime_10ms(int teamID);
  unsigned long GetPossessionTime_ms(int teamID) { return possessionTime_ms[teamID]; }
  float GetPossessionFactor_60seconds() {
    return possession60seconds / 60.0f * 0.5f + 0.5f;
  }  // REMEMBER THESE ARE IRL INGAME SECONDS (because, I guess the tactics should be based on irl
     // possession time instead of gametime? not sure yet, think about this)
  void AddShot(int teamID) { shots[teamID] += 1; }
  int GetShots(int teamID) { return shots[teamID]; }
  void AddShotOnTarget(int teamID) { shotsOnTarget[teamID] += 1; }
  int GetShotsOnTarget(int teamID) { return shotsOnTarget[teamID]; }

  void RecordShotEvent(int teamID, float posX, float posY, bool onTarget, bool isGoal,
                       int minute) {
    if (teamID < 0 || teamID > 1)
      return;
    // Simple distance-and-angle xG model against pitch goal at (+/-55, 0)
    const float goalX = (posX >= 0.0f) ? 55.0f : -55.0f;
    const float dx = std::fabs(goalX - posX);
    const float dy = std::fabs(posY);
    const float dist = std::sqrt(dx * dx + dy * dy);
    float xg = 0.62f * std::exp(-dist / 13.5f);
    if (dy > 14.0f)
      xg *= 0.6f;
    if (onTarget)
      xg = std::min(0.88f, xg * 1.25f);
    if (isGoal)
      xg = std::max(xg, 0.14f);
    xg = std::clamp(xg, 0.02f, 0.90f);

    ShotEvent ev;
    ev.teamID = teamID;
    ev.posX = posX;
    ev.posY = posY;
    ev.xG = xg;
    ev.onTarget = onTarget;
    ev.isGoal = isGoal;
    ev.minute = minute;
    shotEvents.push_back(ev);
    xGTotal[teamID] += xg;
    if (dx <= 16.5f && dy <= 20.16f) {
      shotsInsideBox[teamID]++;
    }
  }
  const std::vector<ShotEvent>& GetShotEvents() const { return shotEvents; }
  float GetXG(int teamID) const { return (teamID >= 0 && teamID <= 1) ? xGTotal[teamID] : 0.0f; }
  int GetShotsInsideBox(int teamID) const {
    return (teamID >= 0 && teamID <= 1) ? shotsInsideBox[teamID] : 0;
  }

  // Penalty shootout result (tracked separately from normal-time goals)
  void SetShootoutPlayed(bool played) { shootoutPlayed = played; }
  bool WasShootoutPlayed() const { return shootoutPlayed; }
  void SetShootoutScore(int teamID, int score) {
    if (teamID >= 0 && teamID <= 1)
      shootoutScore[teamID] = score;
  }
  int GetShootoutScore(int teamID) const {
    return (teamID >= 0 && teamID <= 1) ? shootoutScore[teamID] : 0;
  }

  // pass tracking
  void AddPassAttempt(int teamID) {
    passAttempts[teamID]++;
    pendingPassTeamID = teamID;
  }
  void RecordBallTouch(int receivingTeamID) {
    if (pendingPassTeamID == receivingTeamID) {
      passesCompleted[receivingTeamID]++;
    }
    pendingPassTeamID = -1;
  }
  int GetPassAttempts(int teamID) const { return passAttempts[teamID]; }
  int GetPassesCompleted(int teamID) const { return passesCompleted[teamID]; }

  // foul tracking
  void AddFoul(int teamID) { foulsCommitted[teamID]++; }
  int GetFouls(int teamID) const { return foulsCommitted[teamID]; }

  // Database IDs of the players who scored for a team, one entry per goal
  // (own goals are not credited to anyone).
  void AddGoalScorer(int teamID, int playerDatabaseID, const std::string& minute = "") {
    goalScorers[teamID].push_back(playerDatabaseID);
    goalMinutes[teamID].push_back(minute);
  }
  const std::vector<int>& GetGoalScorers(int teamID) const { return goalScorers[teamID]; }
  // Parallel to GetGoalScorers: when each goal was scored ("23'", "45+1'").
  const std::vector<std::string>& GetGoalMinutes(int teamID) const { return goalMinutes[teamID]; }

  // whether this match's result has already been written to match history
  bool IsHistorySaved() const { return historySaved; }
  void SetHistorySaved(bool value) { historySaved = value; }

protected:
  std::array<std::unique_ptr<TeamData>, 2> teamData;

  int goalCount[2];

  unsigned long possessionTime_ms[2];
  float possession60seconds;  // -600 to 600 for possession of team 1 / 2 respectively
  int shots[2];
  int shotsOnTarget[2];

  int passAttempts[2];
  int passesCompleted[2];
  int pendingPassTeamID;

  int foulsCommitted[2];

  std::array<std::vector<int>, 2> goalScorers;
  std::array<std::vector<std::string>, 2> goalMinutes;

  std::vector<ShotEvent> shotEvents;
  float xGTotal[2] = {0.0f, 0.0f};
  int shotsInsideBox[2] = {0, 0};

  bool shootoutPlayed = false;
  int shootoutScore[2] = {0, 0};

  bool historySaved;
};

#endif
