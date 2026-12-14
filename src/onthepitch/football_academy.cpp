#include "football_academy.hpp"

#include <algorithm>
#include <cmath>

using namespace blunted;

namespace {

// GFootball normalized Y spans [-0.42, +0.42] across the pitch width.
constexpr float kGFootballNormHalfY = 0.42f;

AcademyPlayerSpawn MakeSpawn(float nx, float ny, float lookNx, float lookNy, float pitchHalfW,
                             float pitchHalfH, bool isGK = false, bool lazy = false,
                             bool control = false) {
  AcademyPlayerSpawn spawn;
  spawn.position = GFootballNormToPitchMeters(nx, ny, pitchHalfW, pitchHalfH);
  spawn.facingTarget = GFootballNormToPitchMeters(lookNx, lookNy, pitchHalfW, pitchHalfH);
  spawn.isGoalie = isGK;
  spawn.lazy = lazy;
  spawn.designatedControl = control;
  return spawn;
}

}  // namespace

Vector3 GFootballNormToPitchMeters(float nx, float ny, float pitchHalfW, float pitchHalfH) {
  const float x = clamp(nx, -0.99f, 0.99f) * pitchHalfW;
  const float y = clamp(ny / kGFootballNormHalfY, -0.98f, 0.98f) * pitchHalfH;
  return Vector3(x, y, 0.0f);
}

void GFootballRewardTracker::Reset(const Vector3& initialBallPos, float pitchHalfW) {
  const float startProgress =
      clamp((initialBallPos.coords[0] + pitchHalfW) / std::max(1.0f, pitchHalfW * 2.0f), 0.0f,
            1.0f);
  bestProgress = startProgress;
  // Seed baseline zone so only forward advancement earns checkpoints.
  collectedCheckpoints = clamp(static_cast<int>(std::floor(startProgress * kNumCheckpoints)), 0,
                               kNumCheckpoints);
  episodeReward = 0.0f;
  terminalReached = false;
}

float GFootballRewardTracker::Update(const Vector3& ballPos, bool homeHasPossession,
                                     bool scoredGoal, bool failedAttempt, float pitchHalfW) {
  if (terminalReached)
    return 0.0f;

  float stepDelta = 0.0f;

  if (scoredGoal) {
    const int remaining = std::max(0, kNumCheckpoints - collectedCheckpoints);
    stepDelta += static_cast<float>(remaining) * kCheckpointStepReward;
    collectedCheckpoints = kNumCheckpoints;
    bestProgress = 1.0f;
    stepDelta += 1.0f;
    episodeReward += stepDelta;
    terminalReached = true;
    return stepDelta;
  }

  if (failedAttempt) {
    stepDelta -= 1.0f;
    episodeReward += stepDelta;
    terminalReached = true;
    return stepDelta;
  }

  const float progress =
      clamp((ballPos.coords[0] + pitchHalfW) / std::max(1.0f, pitchHalfW * 2.0f), 0.0f, 1.0f);
  if (homeHasPossession && progress > bestProgress) {
    bestProgress = progress;
    const int targetZone =
        clamp(static_cast<int>(std::floor(progress * kNumCheckpoints)), 0, kNumCheckpoints);
    if (targetZone > collectedCheckpoints) {
      stepDelta += static_cast<float>(targetZone - collectedCheckpoints) * kCheckpointStepReward;
      collectedCheckpoints = targetZone;
      episodeReward += stepDelta;
    }
  }
  return stepDelta;
}

std::vector<FootballAcademyScenarioId> GetAllAcademyScenarioIds() {
  return {
      FootballAcademyScenarioId::EmptyGoalClose,
      FootballAcademyScenarioId::OneGoalWithKeeper,
      FootballAcademyScenarioId::EmptyGoal,
      FootballAcademyScenarioId::RunToScore,
      FootballAcademyScenarioId::RunToScoreWithKeeper,
      FootballAcademyScenarioId::PassAndShootWithKeeper,
      FootballAcademyScenarioId::RunPassAndShootWithKeeper,
      FootballAcademyScenarioId::ThreeVsOneWithKeeper,
      FootballAcademyScenarioId::Corner,
      FootballAcademyScenarioId::CounterattackEasy,
      FootballAcademyScenarioId::CounterattackHard,
      FootballAcademyScenarioId::SingleGoalVersusLazy,
  };
}

FootballAcademyScenarioId ParseAcademyScenarioKey(const std::string& key) {
  if (key == "academy_empty_goal_close")
    return FootballAcademyScenarioId::EmptyGoalClose;
  if (key == "academy_empty_goal")
    return FootballAcademyScenarioId::EmptyGoal;
  if (key == "academy_run_to_score")
    return FootballAcademyScenarioId::RunToScore;
  if (key == "academy_run_to_score_with_keeper")
    return FootballAcademyScenarioId::RunToScoreWithKeeper;
  if (key == "academy_pass_and_shoot_with_keeper")
    return FootballAcademyScenarioId::PassAndShootWithKeeper;
  if (key == "academy_run_pass_and_shoot_with_keeper")
    return FootballAcademyScenarioId::RunPassAndShootWithKeeper;
  if (key == "academy_3_vs_1_with_keeper")
    return FootballAcademyScenarioId::ThreeVsOneWithKeeper;
  if (key == "academy_corner")
    return FootballAcademyScenarioId::Corner;
  if (key == "academy_counterattack_easy")
    return FootballAcademyScenarioId::CounterattackEasy;
  if (key == "academy_counterattack_hard")
    return FootballAcademyScenarioId::CounterattackHard;
  if (key == "academy_single_goal_versus_lazy")
    return FootballAcademyScenarioId::SingleGoalVersusLazy;
  if (key == "academy_one_goal_with_keeper")
    return FootballAcademyScenarioId::OneGoalWithKeeper;
  return FootballAcademyScenarioId::None;
}

FootballAcademyScenario BuildAcademyScenario(FootballAcademyScenarioId id, float pitchHalfW,
                                             float pitchHalfH) {
  FootballAcademyScenario s;
  s.id = id;

  switch (id) {
    case FootballAcademyScenarioId::EmptyGoalClose: {
      s.key = "academy_empty_goal_close";
      s.titleLocaleKey = "academy_scen_empty_goal_close";
      s.descLocaleKey = "academy_desc_empty_goal_close";
      s.attackersCount = 1;
      s.defendersCount = 0;
      s.endOnPossessionLoss = true;
      s.ballPosition = GFootballNormToPitchMeters(0.75f, 0.0f, pitchHalfW, pitchHalfH);
      s.homeSpawns.push_back(MakeSpawn(0.73f, 0.0f, 1.0f, 0.0f, pitchHalfW, pitchHalfH, false,
                                       false, true));
      // Keep 1 passive off-ball bench spectator safely away from goal so AI helpers remain valid.
      s.awaySpawns.push_back(MakeSpawn(-0.96f, -0.40f, 0.0f, 0.0f, pitchHalfW, pitchHalfH, false,
                                       true, false));
    } break;

    case FootballAcademyScenarioId::EmptyGoal: {
      s.key = "academy_empty_goal";
      s.titleLocaleKey = "academy_scen_empty_goal";
      s.descLocaleKey = "academy_desc_empty_goal";
      s.attackersCount = 1;
      s.defendersCount = 0;
      s.endOnPossessionLoss = true;
      s.ballPosition = GFootballNormToPitchMeters(0.05f, 0.0f, pitchHalfW, pitchHalfH);
      s.homeSpawns.push_back(MakeSpawn(0.02f, 0.0f, 1.0f, 0.0f, pitchHalfW, pitchHalfH, false,
                                       false, true));
      s.awaySpawns.push_back(MakeSpawn(-0.96f, -0.40f, 0.0f, 0.0f, pitchHalfW, pitchHalfH, false,
                                       true, false));
    } break;

    case FootballAcademyScenarioId::RunToScore: {
      s.key = "academy_run_to_score";
      s.titleLocaleKey = "academy_scen_run_to_score";
      s.descLocaleKey = "academy_desc_run_to_score";
      s.attackersCount = 1;
      s.defendersCount = 5;
      s.endOnPossessionLoss = true;
      s.ballPosition = GFootballNormToPitchMeters(0.04f, 0.0f, pitchHalfW, pitchHalfH);
      s.homeSpawns.push_back(MakeSpawn(0.02f, 0.0f, 1.0f, 0.0f, pitchHalfW, pitchHalfH, false,
                                       false, true));
      const float defY[5] = {-0.26f, -0.13f, 0.0f, 0.13f, 0.26f};
      for (int i = 0; i < 5; ++i) {
        s.awaySpawns.push_back(MakeSpawn(-0.18f, defY[i], 1.0f, defY[i], pitchHalfW, pitchHalfH));
      }
    } break;

    case FootballAcademyScenarioId::RunToScoreWithKeeper: {
      s.key = "academy_run_to_score_with_keeper";
      s.titleLocaleKey = "academy_scen_run_to_score_keeper";
      s.descLocaleKey = "academy_desc_run_to_score_keeper";
      s.attackersCount = 1;
      s.defendersCount = 6;
      s.endOnPossessionLoss = true;
      s.ballPosition = GFootballNormToPitchMeters(0.04f, 0.0f, pitchHalfW, pitchHalfH);
      s.homeSpawns.push_back(MakeSpawn(0.02f, 0.0f, 1.0f, 0.0f, pitchHalfW, pitchHalfH, false,
                                       false, true));
      s.awaySpawns.push_back(MakeSpawn(0.96f, 0.0f, 0.0f, 0.0f, pitchHalfW, pitchHalfH, true));
      const float defY[5] = {-0.26f, -0.13f, 0.0f, 0.13f, 0.26f};
      for (int i = 0; i < 5; ++i) {
        s.awaySpawns.push_back(MakeSpawn(-0.18f, defY[i], 1.0f, defY[i], pitchHalfW, pitchHalfH));
      }
    } break;

    case FootballAcademyScenarioId::PassAndShootWithKeeper: {
      s.key = "academy_pass_and_shoot_with_keeper";
      s.titleLocaleKey = "academy_scen_pass_shoot";
      s.descLocaleKey = "academy_desc_pass_shoot";
      s.attackersCount = 2;
      s.defendersCount = 2;
      s.endOnPossessionLoss = true;
      s.ballPosition = GFootballNormToPitchMeters(0.68f, -0.28f, pitchHalfW, pitchHalfH);
      s.homeSpawns.push_back(MakeSpawn(0.66f, -0.28f, 0.85f, 0.0f, pitchHalfW, pitchHalfH, false,
                                       false, true));
      s.homeSpawns.push_back(MakeSpawn(0.72f, 0.04f, 1.0f, 0.0f, pitchHalfW, pitchHalfH));
      s.awaySpawns.push_back(MakeSpawn(0.96f, 0.0f, 0.6f, 0.0f, pitchHalfW, pitchHalfH, true));
      s.awaySpawns.push_back(MakeSpawn(0.78f, -0.20f, 0.6f, -0.28f, pitchHalfW, pitchHalfH));
    } break;

    case FootballAcademyScenarioId::RunPassAndShootWithKeeper: {
      s.key = "academy_run_pass_and_shoot_with_keeper";
      s.titleLocaleKey = "academy_scen_run_pass_shoot";
      s.descLocaleKey = "academy_desc_run_pass_shoot";
      s.attackersCount = 2;
      s.defendersCount = 2;
      s.endOnPossessionLoss = true;
      s.ballPosition = GFootballNormToPitchMeters(0.55f, -0.28f, pitchHalfW, pitchHalfH);
      s.homeSpawns.push_back(MakeSpawn(0.53f, -0.28f, 0.90f, -0.10f, pitchHalfW, pitchHalfH, false,
                                       false, true));
      s.homeSpawns.push_back(MakeSpawn(0.65f, 0.06f, 1.0f, 0.0f, pitchHalfW, pitchHalfH));
      s.awaySpawns.push_back(MakeSpawn(0.96f, 0.0f, 0.5f, 0.0f, pitchHalfW, pitchHalfH, true));
      s.awaySpawns.push_back(MakeSpawn(0.76f, 0.02f, 0.6f, 0.06f, pitchHalfW, pitchHalfH));
    } break;

    case FootballAcademyScenarioId::ThreeVsOneWithKeeper: {
      s.key = "academy_3_vs_1_with_keeper";
      s.titleLocaleKey = "academy_scen_3v1";
      s.descLocaleKey = "academy_desc_3v1";
      s.attackersCount = 3;
      s.defendersCount = 2;
      s.endOnPossessionLoss = true;
      s.ballPosition = GFootballNormToPitchMeters(0.60f, 0.0f, pitchHalfW, pitchHalfH);
      s.homeSpawns.push_back(MakeSpawn(0.58f, 0.0f, 1.0f, 0.0f, pitchHalfW, pitchHalfH, false,
                                       false, true));
      s.homeSpawns.push_back(MakeSpawn(0.63f, -0.18f, 1.0f, 0.0f, pitchHalfW, pitchHalfH));
      s.homeSpawns.push_back(MakeSpawn(0.63f, 0.18f, 1.0f, 0.0f, pitchHalfW, pitchHalfH));
      s.awaySpawns.push_back(MakeSpawn(0.96f, 0.0f, 0.5f, 0.0f, pitchHalfW, pitchHalfH, true));
      s.awaySpawns.push_back(MakeSpawn(0.76f, 0.0f, 0.58f, 0.0f, pitchHalfW, pitchHalfH));
    } break;

    case FootballAcademyScenarioId::Corner: {
      s.key = "academy_corner";
      s.titleLocaleKey = "academy_scen_corner";
      s.descLocaleKey = "academy_desc_corner";
      s.attackersCount = 5;
      s.defendersCount = 5;
      s.startWithCornerSetPiece = true;
      s.endOnPossessionLoss = true;
      s.ballPosition = Vector3(pitchHalfW - 0.35f, pitchHalfH - 0.35f, 0.0f);
      // Corner taker + 4 box attackers
      s.homeSpawns.push_back(MakeSpawn(0.96f, 0.40f, 0.80f, 0.0f, pitchHalfW, pitchHalfH, false,
                                       false, true));
      s.homeSpawns.push_back(MakeSpawn(0.84f, -0.06f, 1.0f, 0.0f, pitchHalfW, pitchHalfH));
      s.homeSpawns.push_back(MakeSpawn(0.82f, 0.06f, 1.0f, 0.0f, pitchHalfW, pitchHalfH));
      s.homeSpawns.push_back(MakeSpawn(0.78f, -0.14f, 1.0f, 0.0f, pitchHalfW, pitchHalfH));
      s.homeSpawns.push_back(MakeSpawn(0.76f, 0.12f, 1.0f, 0.0f, pitchHalfW, pitchHalfH));
      // Keeper + 4 box defenders
      s.awaySpawns.push_back(MakeSpawn(0.96f, 0.0f, 0.8f, 0.2f, pitchHalfW, pitchHalfH, true));
      s.awaySpawns.push_back(MakeSpawn(0.88f, -0.05f, 0.8f, 0.2f, pitchHalfW, pitchHalfH));
      s.awaySpawns.push_back(MakeSpawn(0.88f, 0.05f, 0.8f, 0.2f, pitchHalfW, pitchHalfH));
      s.awaySpawns.push_back(MakeSpawn(0.82f, -0.10f, 0.8f, 0.2f, pitchHalfW, pitchHalfH));
      s.awaySpawns.push_back(MakeSpawn(0.82f, 0.10f, 0.8f, 0.2f, pitchHalfW, pitchHalfH));
    } break;

    case FootballAcademyScenarioId::CounterattackEasy: {
      s.key = "academy_counterattack_easy";
      s.titleLocaleKey = "academy_scen_counter_easy";
      s.descLocaleKey = "academy_desc_counter_easy";
      s.attackersCount = 4;
      s.defendersCount = 4;
      s.endOnPossessionLoss = true;
      s.ballPosition = GFootballNormToPitchMeters(0.28f, -0.14f, pitchHalfW, pitchHalfH);
      s.homeSpawns.push_back(MakeSpawn(0.26f, -0.14f, 1.0f, 0.0f, pitchHalfW, pitchHalfH, false,
                                       false, true));
      s.homeSpawns.push_back(MakeSpawn(0.32f, -0.28f, 1.0f, 0.0f, pitchHalfW, pitchHalfH));
      s.homeSpawns.push_back(MakeSpawn(0.32f, 0.06f, 1.0f, 0.0f, pitchHalfW, pitchHalfH));
      s.homeSpawns.push_back(MakeSpawn(0.28f, 0.24f, 1.0f, 0.0f, pitchHalfW, pitchHalfH));
      s.awaySpawns.push_back(MakeSpawn(0.96f, 0.0f, 0.0f, 0.0f, pitchHalfW, pitchHalfH, true));
      s.awaySpawns.push_back(MakeSpawn(0.58f, 0.0f, 0.26f, -0.14f, pitchHalfW, pitchHalfH));
      s.awaySpawns.push_back(MakeSpawn(0.05f, -0.12f, 1.0f, 0.0f, pitchHalfW, pitchHalfH));
      s.awaySpawns.push_back(MakeSpawn(0.05f, 0.14f, 1.0f, 0.0f, pitchHalfW, pitchHalfH));
    } break;

    case FootballAcademyScenarioId::CounterattackHard: {
      s.key = "academy_counterattack_hard";
      s.titleLocaleKey = "academy_scen_counter_hard";
      s.descLocaleKey = "academy_desc_counter_hard";
      s.attackersCount = 4;
      s.defendersCount = 5;
      s.endOnPossessionLoss = true;
      s.ballPosition = GFootballNormToPitchMeters(0.24f, -0.10f, pitchHalfW, pitchHalfH);
      s.homeSpawns.push_back(MakeSpawn(0.22f, -0.10f, 1.0f, 0.0f, pitchHalfW, pitchHalfH, false,
                                       false, true));
      s.homeSpawns.push_back(MakeSpawn(0.28f, -0.26f, 1.0f, 0.0f, pitchHalfW, pitchHalfH));
      s.homeSpawns.push_back(MakeSpawn(0.28f, 0.08f, 1.0f, 0.0f, pitchHalfW, pitchHalfH));
      s.homeSpawns.push_back(MakeSpawn(0.25f, 0.25f, 1.0f, 0.0f, pitchHalfW, pitchHalfH));
      s.awaySpawns.push_back(MakeSpawn(0.96f, 0.0f, 0.0f, 0.0f, pitchHalfW, pitchHalfH, true));
      s.awaySpawns.push_back(MakeSpawn(0.56f, -0.09f, 0.22f, -0.10f, pitchHalfW, pitchHalfH));
      s.awaySpawns.push_back(MakeSpawn(0.56f, 0.11f, 0.22f, -0.10f, pitchHalfW, pitchHalfH));
      s.awaySpawns.push_back(MakeSpawn(0.06f, -0.14f, 1.0f, 0.0f, pitchHalfW, pitchHalfH));
      s.awaySpawns.push_back(MakeSpawn(0.06f, 0.16f, 1.0f, 0.0f, pitchHalfW, pitchHalfH));
    } break;

    case FootballAcademyScenarioId::SingleGoalVersusLazy: {
      s.key = "academy_single_goal_versus_lazy";
      s.titleLocaleKey = "academy_scen_lazy";
      s.descLocaleKey = "academy_desc_lazy";
      s.attackersCount = 11;
      s.defendersCount = 11;
      s.lazyOpponents = true;
      s.endOnPossessionLoss = false;
      s.ballPosition = GFootballNormToPitchMeters(-0.02f, 0.0f, pitchHalfW, pitchHalfH);
      s.homeSpawns.push_back(MakeSpawn(-0.95f, 0.0f, 0.0f, 0.0f, pitchHalfW, pitchHalfH, true));
      s.homeSpawns.push_back(MakeSpawn(-0.04f, 0.0f, 1.0f, 0.0f, pitchHalfW, pitchHalfH, false,
                                       false, true));
      const float atkCoords[9][2] = {{-0.55f, -0.22f}, {-0.55f, -0.08f}, {-0.55f, 0.08f},
                                     {-0.55f, 0.22f},  {-0.25f, -0.18f}, {-0.25f, 0.18f},
                                     {-0.10f, -0.28f}, {-0.10f, 0.28f},  {0.05f, 0.08f}};
      for (int i = 0; i < 9; ++i) {
        s.homeSpawns.push_back(MakeSpawn(atkCoords[i][0], atkCoords[i][1], 1.0f, 0.0f, pitchHalfW,
                                         pitchHalfH));
      }

      s.awaySpawns.push_back(
          MakeSpawn(0.96f, 0.0f, 0.0f, 0.0f, pitchHalfW, pitchHalfH, true, true));
      const float lazyCoords[10][2] = {{0.62f, -0.24f}, {0.62f, -0.08f}, {0.62f, 0.08f},
                                       {0.62f, 0.24f},  {0.34f, -0.20f}, {0.34f, 0.0f},
                                       {0.34f, 0.20f},  {0.15f, -0.15f}, {0.15f, 0.15f},
                                       {0.46f, 0.0f}};
      for (int i = 0; i < 10; ++i) {
        s.awaySpawns.push_back(MakeSpawn(lazyCoords[i][0], lazyCoords[i][1], -1.0f, 0.0f,
                                         pitchHalfW, pitchHalfH, false, true));
      }
    } break;

    case FootballAcademyScenarioId::OneGoalWithKeeper: {
      s.key = "academy_one_goal_with_keeper";
      s.titleLocaleKey = "academy_scen_one_goal_keeper";
      s.descLocaleKey = "academy_desc_one_goal_keeper";
      s.attackersCount = 1;
      s.defendersCount = 1;
      s.lazyOpponents = false;
      s.endOnPossessionLoss = true;
      s.ballPosition = GFootballNormToPitchMeters(0.54f, 0.0f, pitchHalfW, pitchHalfH);
      s.homeSpawns.push_back(
          MakeSpawn(0.52f, 0.0f, 1.0f, 0.0f, pitchHalfW, pitchHalfH, false, false, true));
      s.awaySpawns.push_back(MakeSpawn(0.96f, 0.0f, 0.0f, 0.0f, pitchHalfW, pitchHalfH, true));
    } break;

    case FootballAcademyScenarioId::None:
    case FootballAcademyScenarioId::Count:
    default:
      break;
  }

  return s;
}

bool ScenarioHasGoalkeeper(const FootballAcademyScenario& scen) {
  for (const auto& sp : scen.awaySpawns) {
    if (sp.isGoalie)
      return true;
  }
  return false;
}

void SetAcademyGoalkeeperEnabled(FootballAcademyScenario& scen, bool enabled, float pitchHalfW,
                                 float pitchHalfH) {
  // Strip any existing GK or lazy sideline bench placeholder cleanly.
  auto& aw = scen.awaySpawns;
  aw.erase(std::remove_if(aw.begin(), aw.end(),
                          [](const AcademyPlayerSpawn& sp) { return sp.isGoalie || sp.lazy; }),
           aw.end());

  if (enabled) {
    aw.insert(aw.begin(), MakeSpawn(0.96f, 0.0f, 0.0f, 0.0f, pitchHalfW, pitchHalfH, true));
    scen.defendersCount = static_cast<int>(aw.size());
    scen.lazyOpponents = false;
  } else {
    scen.defendersCount = static_cast<int>(aw.size());
    if (aw.empty()) {
      scen.defendersCount = 0;
    }
  }
}
