#include "matchdata.hpp"

MatchData::MatchData(int team1DatabaseID, int team2DatabaseID,
                     std::unique_ptr<TeamData> preTeam1, std::unique_ptr<TeamData> preTeam2) {
  teamData[0] = (preTeam1 && preTeam1->GetDatabaseID() == team1DatabaseID)
                    ? std::move(preTeam1)
                    : std::make_unique<TeamData>(team1DatabaseID);
  teamData[1] = (preTeam2 && preTeam2->GetDatabaseID() == team2DatabaseID)
                    ? std::move(preTeam2)
                    : std::make_unique<TeamData>(team2DatabaseID);

  goalCount[0] = 0;
  goalCount[1] = 0;

  possessionTime_ms[0] = 0;
  possessionTime_ms[1] = 0;

  shots[0] = 0;
  shots[1] = 0;

  shotsOnTarget[0] = 0;
  shotsOnTarget[1] = 0;
  passAttempts[0] = 0;
  passAttempts[1] = 0;
  passesCompleted[0] = 0;
  passesCompleted[1] = 0;
  pendingPassTeamID = -1;

  foulsCommitted[0] = 0;
  foulsCommitted[1] = 0;

  xGTotal[0] = 0.0f;
  xGTotal[1] = 0.0f;
  shotsInsideBox[0] = 0;
  shotsInsideBox[1] = 0;
  shootoutPlayed = false;
  shootoutScore[0] = 0;
  shootoutScore[1] = 0;

  possession60seconds = 0.0f;
  historySaved = false;
}

void MatchData::AddPossessionTime_10ms(int teamID) {
  possessionTime_ms[teamID] += 10;
  if (teamID == 0)
    possession60seconds = std::max(possession60seconds - 0.01f, -60.0f);
  else if (teamID == 1)
    possession60seconds = std::min(possession60seconds + 0.01f, 60.0f);
  // printf("pos60s: %f\n", possession60seconds);
}
