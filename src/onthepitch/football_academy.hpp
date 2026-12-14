#ifndef _HPP_FOOTBALL_ACADEMY
#define _HPP_FOOTBALL_ACADEMY

#include <string>
#include <vector>

#include "base/math/vector3.hpp"

// Google Research Football (gfootball) Academy scenarios & reward tracking.
enum class FootballAcademyScenarioId {
  None = 0,
  EmptyGoalClose,
  EmptyGoal,
  RunToScore,
  RunToScoreWithKeeper,
  PassAndShootWithKeeper,
  RunPassAndShootWithKeeper,
  ThreeVsOneWithKeeper,
  Corner,
  CounterattackEasy,
  CounterattackHard,
  SingleGoalVersusLazy,
  OneGoalWithKeeper,
  Count
};

struct AcademyPlayerSpawn {
  blunted::Vector3 position;
  blunted::Vector3 facingTarget;
  bool isGoalie = false;
  bool lazy = false;
  bool designatedControl = false;
};

struct FootballAcademyScenario {
  FootballAcademyScenarioId id = FootballAcademyScenarioId::None;
  const char* key = "";
  const char* titleLocaleKey = "";
  const char* descLocaleKey = "";
  int attackersCount = 1;
  int defendersCount = 0;
  bool startWithCornerSetPiece = false;
  bool lazyOpponents = false;
  bool endOnPossessionLoss = false;
  blunted::Vector3 ballPosition;
  blunted::Vector3 ballVelocity;
  std::vector<AcademyPlayerSpawn> homeSpawns;
  std::vector<AcademyPlayerSpawn> awaySpawns;
};

struct GFootballObservation {
  blunted::Vector3 ballPosition;
  blunted::Vector3 ballVelocity;
  float attackProgress = 0.0f;  // 0..1 toward +X goal
  float currentReward = 0.0f;
  float totalReward = 0.0f;
  int activeHomePlayers = 0;
  int activeAwayPlayers = 0;
  int goalsScored = 0;
  int attempts = 0;
};

// Implements google-research/football checkpoints + scoring reward shaping.
// Rewards up to 10 progressive distance checkpoints (+0.1 each) while the ball
// advances toward the opponent goal, plus +1.0 for scoring or -1.0 for failing.
class GFootballRewardTracker {
public:
  static constexpr int kNumCheckpoints = 10;
  static constexpr float kCheckpointStepReward = 0.1f;

  void Reset(const blunted::Vector3& initialBallPos, float pitchHalfW);
  float Update(const blunted::Vector3& ballPos, bool homeHasPossession, bool scoredGoal,
               bool failedAttempt, float pitchHalfW);

  int GetCheckpointsCollected() const { return collectedCheckpoints; }
  float GetEpisodeReward() const { return episodeReward; }
  float GetBestProgress() const { return bestProgress; }

private:
  int collectedCheckpoints = 0;
  float bestProgress = 0.0f;
  float episodeReward = 0.0f;
  bool terminalReached = false;
};

blunted::Vector3 GFootballNormToPitchMeters(float nx, float ny, float pitchHalfW, float pitchHalfH);

std::vector<FootballAcademyScenarioId> GetAllAcademyScenarioIds();
FootballAcademyScenarioId ParseAcademyScenarioKey(const std::string& key);
FootballAcademyScenario BuildAcademyScenario(FootballAcademyScenarioId id, float pitchHalfW,
                                             float pitchHalfH);
bool ScenarioHasGoalkeeper(const FootballAcademyScenario& scen);
void SetAcademyGoalkeeperEnabled(FootballAcademyScenario& scen, bool enabled, float pitchHalfW,
                                 float pitchHalfH);

#endif
