#ifndef _HPP_MATCH
#define _HPP_MATCH

#include <atomic>
#include <fstream>
#include <iostream>
#include <memory>
#include <mutex>

#include "../data/matchdata.hpp"
#include "../menu/ingame/academyhud.hpp"
#include "../menu/ingame/playerhud.hpp"
#include "../menu/ingame/radar.hpp"
#include "../menu/ingame/scoreboard.hpp"
#include "../menu/ingame/statsoverlay.hpp"
#include "../menu/ingame/tacticsdebug.hpp"
#include "../menu/menutask.hpp"
#include "AIsupport/mentalimage.hpp"
#include "ball.hpp"
#include "base/circular_buffer.hpp"
#include "commentary.hpp"
#include "football_academy.hpp"
#include "framework/scheduler.hpp"
#include "officials.hpp"
#include "../online/online_types.hpp"
#include "player/humanoid/animcollection.hpp"
#include "referee.hpp"
#include "scene/objects/audioreceiver.hpp"
#include "scene/objects/camera.hpp"
#include "scene/objects/light.hpp"
#include "scene/objects/sound.hpp"
#include "team.hpp"
#include "types/command.hpp"
#include "types/lockable.hpp"
#include "types/messagequeue.hpp"
#include "utils/gui2/widgets/caption.hpp"

struct ReplaySpatialFrame {
  unsigned long frameTime_ms;
  Vector3 position;
  Quaternion orientation;
};

struct ReplayBallTouchesNetFrame {
  unsigned long frameTime_ms;
  bool ballTouchesNet;
};

struct ReplaySpatial {
  ReplaySpatial(int frameCount) {
    frames = blunted::circular_buffer<ReplaySpatialFrame>(frameCount);
  }
  boost::intrusive_ptr<Spatial> spatial;
  blunted::circular_buffer<ReplaySpatialFrame> frames;
};

struct PlayerBounce {
  Player* opp;
  float force;
};

struct ReplayState {
  ReplayState() { dirty = false; }
  bool dirty;
  unsigned long viewTime_ms;
  int cam;
  float modifierValue;
};

/*
struct MissingAnim {

  MissingAnim() {
    timesMissed = 1;
    angleDifference = 0.0f;
  }

  bool operator == (const MissingAnim &comp) const {
    if (this->outgoingVelocity == comp.outgoingVelocity &&
        this->outgoingDirection.GetDistance(comp.outgoingDirection) < 0.001f &&
        this->outgoingBodyDirection.GetDistance(comp.outgoingBodyDirection) <  0.001f) {
      return true;
    } else {
      return false;
    }
  }

  bool operator < (const MissingAnim &comp) const {
    if (this->timesMissed < comp.timesMissed) return true; else return false;
  }

  Vector3 outgoingDirection;
  e_Velocity outgoingVelocity;
  Vector3 outgoingBodyDirection;
  mutable int timesMissed;
  mutable radian angleDifference;
};
*/

enum class e_CameraType : int {
  Wide = 0,
  MidRange = 1,
  Long = 2,
  PitchSide = 3,
  LiveBroadcast = 4,
  Blimp = 5,
  Player = 6,
  Vertical = 7,
  Count = 8
};

class Match {
public:
  Match(MatchData* matchData, const std::vector<IHIDevice*>& controllers);
  virtual ~Match();

  void Exit();

  void SetRandomSunParams();
  void SetMatchEnvironment(int timeOfDay, int weather);
  int GetTimeOfDay() const { return matchTimeOfDay; }
  int GetWeather() const { return matchWeather; }

  bool IsAcademyMode() const { return academyScenario.id != FootballAcademyScenarioId::None; }
  bool IsAcademyLazyPlayer(const Player* p) const;
  const FootballAcademyScenario& GetActiveAcademyScenario() const { return academyScenario; }
  GFootballObservation GetAcademyObservation() const;
  void ApplyAcademyScenario(FootballAcademyScenarioId id);
  void ResetAcademyScenario();
  bool IsAcademyWithKeeper() const { return academyWithKeeper; }
  void SetAcademyGoalkeeper(bool enabled);
  void ToggleAcademyGoalkeeper();
  void RequestAcademyGoalkeeperToggle();

  boost::intrusive_ptr<Node> GetFullbodyNode() { return fullbodyNode; }
  std::map<Vector3, Vector3>& GetColorCoords() { return colorCoords; }
  void ApplyStadiumTheme(boost::intrusive_ptr<Node> stadiumNode, int stadiumChoice);
  void RandomizeAdboards(boost::intrusive_ptr<Node> stadiumNode);
  void UpdateControllerSetup();
  // Rumbles only the gamepads controlling a team in this match (each pad's
  // own rumble-strength option still applies).
  void RumblePlayingPads(float lowFrequency, float highFrequency, unsigned int duration_ms);

  // Shows or hides the radar and player panels. Overlay pages (pause, replay,
  // half time, full time) hide them so they do not show through or overlap.
  void SetHUDVisible(bool visible);

  void SpamMessage(const std::string& msg, int time_ms = 3000);
  void TriggerCommentary(CommentaryEvent event);
  void TriggerPlayerCommentary(Player* player, bool isGoal = false);
  void TriggerShotDrama(int attackingTeamID, const Vector3& shotOrigin, float shotSpeed);
  void ExtendShotDramaForSave(int defendingTeamID, const Vector3& savePos, bool caught);
  void TriggerCameraShake(float intensity, int duration_ms);
  void TriggerImpactFreeze(int duration_ms);
  bool IsShotDramaActive() const { return shotDramaTimer_ms > 0; }
  bool IsRecentShotThreat() const {
    return shotDramaTimer_ms > 0 ||
           (recentShotActive && lastShotTriggerTime_ms > 0 && actualTime_ms >= lastShotTriggerTime_ms &&
            (actualTime_ms - lastShotTriggerTime_ms) <= 2200);
  }
  void ClearShotDrama();
  int GetScore(int teamID) { return matchData->GetGoalCount(teamID); }
  Ball* GetBall() { return ball.get(); }
  Team* GetTeam(int teamID) { return teams[teamID].get(); }
  Player* GetPlayer(int playerID);
  void GetAllTeamPlayers(int teamID, std::vector<Player*>& players);
  void GetActiveTeamPlayers(int teamID, std::vector<Player*>& players);
  void GetOfficialPlayers(std::vector<PlayerBase*>& players);

  std::shared_ptr<AnimCollection> GetAnimCollection() { return anims; }

  const MentalImage* GetMentalImage(int history_ms);
  void UpdateLatestMentalImageBallPredictions();

  void ResetSituation(const Vector3& focusPos);

  void Pause(bool doPause);
  bool GetPause() { return pause; }
  void SetMatchPhase(e_MatchPhase newMatchPhase);
  e_MatchPhase GetMatchPhase() const { return matchPhase; }
  // The minute the current period ends at: 45, 90, 105 or 120.
  int PeriodEndMinute() const;
  // Added minutes announced for this period, or -1 before its end.
  int GetAddedMinutes() const { return addedMinutes; }
  // When the referee may end the period: its end plus the added time.
  unsigned long GetPeriodEndTime_ms() const;

  void StartPlay() { inPlay = true; }
  void StopPlay() { inPlay = false; }
  bool IsInPlay() const { return inPlay; }

  void StartSetPiece() { inSetPiece = true; }
  void StopSetPiece() { inSetPiece = false; }
  bool IsInSetPiece() const { return inSetPiece; }
  Referee* GetReferee() { return referee.get(); }
  Officials* GetOfficials() { return officials.get(); }
  Gui2ScoreBoard* GetScoreboard() const { return scoreboard.get(); }
  const RefereeBuffer& GetRefereeBuffer() { return referee->GetBuffer(); };

  // Penalty Shootout (after drawn 120' Extra Time)
  bool IsPenaltyShootoutActive() const { return shootoutActive; }
  void StartPenaltyShootout();
  void RecordPenaltyShootoutOutcome(bool scored);
  int GetShootoutScore(int teamID) const {
    return (teamID >= 0 && teamID <= 1) ? shootoutScore[teamID] : 0;
  }
  int GetShootoutKicks(int teamID) const {
    return (teamID >= 0 && teamID <= 1) ? shootoutKicks[teamID] : 0;
  }
  int GetShootoutTurnTeam() const { return shootoutTurnTeam; }
  bool ShouldEndShootout() const;
  int AdvanceShootoutTurn();
  bool IsShootoutKickResolved() const { return shootoutKickResolved; }
  void ResetShootoutKickResolved() { shootoutKickResolved = false; }

  void SetGoalScored(bool onOff) {
    if (onOff == false)
      ballIsInGoal = false;
    goalScored = onOff;
  }
  bool IsGoalScored() const { return goalScored; }
  int GetLastGoalTeamID() const { return lastGoalTeamID; }
  void SetLastTouchTeamID(int id, e_TouchType touchType = e_TouchType_Intentional_Kicked) {
    lastTouchTeamIDs[touchType] = id;
    lastTouchTeamID = id;
    referee->BallTouched();
  }
  int GetLastTouchTeamID(e_TouchType touchType) const { return lastTouchTeamIDs[touchType]; }
  int GetLastTouchTeamID() const { return lastTouchTeamID; }
  Team* GetLastTouchTeam(e_TouchType touchType) {
    if (lastTouchTeamIDs[touchType] != -1)
      return teams[lastTouchTeamIDs[touchType]].get();
    else
      return 0;
  }
  Team* GetLastTouchTeam() {
    if (lastTouchTeamID != -1)
      return teams[lastTouchTeamID].get();
    else
      return teams[0].get();
  }
  Player* GetLastTouchPlayer(e_TouchType touchType) {
    if (GetLastTouchTeam(touchType))
      return GetLastTouchTeam(touchType)->GetLastTouchPlayer(touchType);
    else
      return 0;
  }
  Player* GetLastTouchPlayer() {
    if (GetLastTouchTeam())
      return GetLastTouchTeam()->GetLastTouchPlayer();
    else
      return 0;
  }
  float GetLastTouchBias(int decay_ms, unsigned long time_ms = 0) {
    if (GetLastTouchTeam())
      return GetLastTouchTeam()->GetLastTouchBias(decay_ms, time_ms);
    else
      return 0;
  }
  bool IsBallInGoal() const { return ballIsInGoal; }

  signed int GetBestPossessionTeamID();
  Player* GetDesignatedPossessionPlayer() { return designatedPossessionPlayer; }
  Player* GetBallRetainer() { return ballRetainer; }
  void SetBallRetainer(Player* retainer) { ballRetainer = retainer; }

  float GetAveragePossessionSide(int time_ms) const {
    return possessionSideHistory->GetAverage(time_ms);
  }

  unsigned long GetIterations() const { return iterations.GetData(); }
  unsigned long GetMatchTime_ms() const { return matchTime_ms; }
  unsigned long GetActualTime_ms() const { return actualTime_ms; }

  void GameOver();

  void AddExcitementBoost(float amount, int duration_ms);
  void ToggleStatsOverlay();

  void GetCameraParams(float& zoom, float& height, float& fov, float& angleFactor);
  void SetCameraParams(float zoom, float height, float fov, float angleFactor);
  int GetCameraType() const { return cameraType; }
  void SetCameraType(int type);
  int GetCameraFollow() const { return cameraFollow; }
  void SetCameraFollow(int follow);
  void RefreshPausedCamera();

  void UpdateIngameCamera();

  boost::intrusive_ptr<Camera> GetCamera() { return camera; }
  Quaternion GetCameraWorldOrientation() const { return cameraNodeOrientation * cameraOrientation; }
  bool IsWorldPosNearCamera(const Vector3& worldPos, float padMeters = 6.5f) const;
  std::shared_ptr<AnimCollection> GetAnims() { return anims; }

  void Get();
  void Process();
  void PreparePutBuffers();
  void FetchPutBuffers();
  void Put();

  boost::intrusive_ptr<Node> GetDynamicNode();

  void ApplyReplayFrame(unsigned long replayTime_ms);

  void FollowCamera(Quaternion& orientation, Quaternion& nodeOrientation, Vector3& position,
                    float& FOV, const Vector3& targetPosition, float zoom);
  void SetReplayCamera(int camType, const Vector3& target, float modifierValue);

  void SetAutoUpdateIngameCamera(bool autoUpdate = true) {
    if (autoUpdate != autoUpdateIngameCamera) {
      camPos.clear();
      autoUpdateIngameCamera = autoUpdate;
    }
  }

  int GetReplaySize_ms();
  int GetReplayCamCount();

  void ProcessReplayMessages();
  Lockable<ReplayState> replayState;

  MatchData* GetMatchData() { return matchData; }

  float GetMatchDurationFactor() const { return matchDurationFactor; }
  float GetMatchDifficulty() const { return matchDifficulty; }

  std::vector<Vector3>& GetAnimPositionCache(Animation* anim) {
    return animPositionCache.find(anim)->second;
  }

  void UploadGoalNetting();

  unsigned long GetPreviousProcessTime_ms() {
    return previousProcessTime_ms;
  }  // always around 10ms, not a very useful function, probably
  unsigned long GetPreviousPreparePutTime_ms() { return previousPreparePutTime_ms; }
  unsigned long GetPreviousPutTime_ms() { return previousPutTime_ms; }
  int GetTimeSincePreviousProcess_ms() { return timeSincePreviousProcess_ms; }
  int GetTimeSincePreviousPreparePut_ms() { return timeSincePreviousPreparePut_ms; }
  int GetTimeSincePreviousPut_ms() { return timeSincePreviousPut_ms; }

  // void AddMissingAnim(const MissingAnim &someAnim);

  // not sure about how signals work in this game at the moment. whole menu/game thing needs a
  // rethink, i guess
  boost::signals2::signal<void(Match*)> sig_OnMatchPhaseChange;
  boost::signals2::signal<void(Match*)> sig_OnShortReplayMoment;
  boost::signals2::signal<void(Match*)> sig_OnExtendedReplayMoment;
  boost::signals2::signal<void(Match*)> sig_OnGameOver;
  boost::signals2::signal<void(Match*)> sig_OnCreatedMatch;
  boost::signals2::signal<void(Match*)> sig_OnExitedMatch;

protected:
  void GetReplaySpatials(std::list<boost::intrusive_ptr<Spatial>>& spatials);
  void CaptureReplayFrame(unsigned long replayTime_ms);
  bool CheckForGoal(signed int side);

  void CalculateBestPossessionTeamID();
  void UpdateCrowdAudio();
  void CheckHumanoidCollisions();
  void CheckHumanoidCollision(Player* p1, Player* p2, std::vector<PlayerBounce>& p1Bounce,
                              std::vector<PlayerBounce>& p2Bounce);
  void CheckBallCollisions();

  void PrepareGoalNetting();
  void UpdateGoalNetting(bool ballTouchesNet = false);

  // for stuff like animation smoothing, we could need the time elapsed since last Put() and such
  unsigned long previousProcessTime_ms;
  unsigned long previousPreparePutTime_ms;
  unsigned long previousPutTime_ms;
  int timeSincePreviousProcess_ms;
  int timeSincePreviousPreparePut_ms;
  int timeSincePreviousPut_ms;

  MatchData* matchData;
  std::unique_ptr<Team> teams[2];

  std::unique_ptr<Officials> officials;

  boost::intrusive_ptr<Node> dynamicNode;

  boost::intrusive_ptr<Node> cameraNode;
  boost::intrusive_ptr<Camera> camera;
  boost::intrusive_ptr<AudioReceiver> audioReceiver;
  boost::intrusive_ptr<Node> sunNode;

  boost::intrusive_ptr<Node> stadiumNode;
  boost::intrusive_ptr<Node> goalsNode;

  int matchTimeOfDay = 0;  // 0 = Day, 1 = Sunset, 2 = Night
  int matchWeather = 0;    // 0 = Clear, 1 = Overcast, 2 = Rainy

  // camera user settings
  float cameraUserZoom;
  float cameraUserHeight;
  float cameraUserFOV;
  float cameraUserAngleFactor;
  int cameraType = 0;    // 0..7 PES 2013 camera types
  int cameraFollow = 0;  // 0 = Ball, 1 = Active Player

  std::shared_ptr<AnimCollection> anims;

  const std::vector<IHIDevice*>& controllers;

  std::unique_ptr<Ball> ball;

  std::vector<std::shared_ptr<MentalImage>>
      mentalImages;  // [index] == index * 10 ms ago ([0] == now)

  std::unique_ptr<Gui2ScoreBoard> scoreboard;
  std::unique_ptr<Gui2PlayerHUD> playerHUD;
  std::unique_ptr<Gui2AcademyHUD> academyHUD;
  std::unique_ptr<Gui2Radar> radar;
  std::unique_ptr<Gui2TacticsDebug> tacticsDebug;
  std::unique_ptr<Gui2Caption> messageCaption;
  std::unique_ptr<Gui2StatsOverlay> statsOverlay;
  unsigned long messageCaptionRemoveTime_ms;

  // HUD changes asked for on the game thread (Process, menu events) and
  // applied in Put on the graphics thread, so each widget is only drawn from
  // one thread. Drawing the same caption from both corrupted the heap.
  std::mutex hudRequestMutex;
  std::string pendingMessage;
  int pendingMessageTime_ms = 0;
  bool hasPendingMessage = false;
  bool pendingStatsToggle = false;
  std::atomic<bool> pendingAcademyGkToggle{false};
  std::atomic<bool> academyWithKeeper{true};
  bool academyPrevKeeperKey = false;
  int hudAcademyGoals = 0;
  int hudAcademyAttempts = 0;
  float hudAcademyReward = 0.0f;
  float hudAcademyProgress = 0.0f;

  mutable Lockable<unsigned long> iterations;
  TaskSequenceInfo gameSequenceInfo;
  unsigned long matchTime_ms;
  double matchTimeExact_ms;
  unsigned long actualTime_ms;
  unsigned long buf_matchTime_ms;
  unsigned long buf_actualTime_ms;
  unsigned long fetchedbuf_matchTime_ms;
  unsigned long fetchedbuf_actualTime_ms;
  unsigned long goalScoredTimer;

  bool pause;
  e_MatchPhase matchPhase;  // 0 - first half; 1 - second half; 2 - 1st extra time; 3 - 2nd extra
                            // time; 4 - penalties
  bool inPlay;
  bool inSetPiece;
  bool goalScored;  // true after goal scored, false again after next match state change
  bool ballIsInGoal;
  int lastGoalTeamID;
  bool shootoutActive = false;
  bool shootoutKickResolved = false;
  int shootoutTurnTeam = 0;
  int shootoutScore[2] = {0, 0};
  int shootoutKicks[2] = {0, 0};
  Player* lastGoalScorer;
  int lastTouchTeamIDs[e_TouchType_SIZE];
  int lastTouchTeamID;
  signed int bestPossessionTeamID;
  Player* designatedPossessionPlayer;
  Player* ballRetainer;

  bool gameOver;
  // Stoppage time for the current period: goals and cards so far, and the
  // added minutes once announced (-1 until the period reaches its end).
  int periodGoals = 0;
  int periodStartCards = 0;
  // Atomic: Put reads it on the graphics thread for the scoreboard.
  std::atomic<int> addedMinutes{-1};
  int TotalCards() const;
  bool gameOverSignalled = false;

  boost::intrusive_ptr<Node> fullbodyNode;
  std::map<Vector3, Vector3> colorCoords;

  std::unique_ptr<ValueHistory<float>> possessionSideHistory;

  bool autoUpdateIngameCamera;

  // camera
  Quaternion cameraOrientation;
  Quaternion cameraNodeOrientation;
  Vector3 cameraNodePosition;
  float cameraFOV;
  float cameraNearCap;
  float cameraFarCap;

  TemporalSmoother<Quaternion> buf_cameraOrientation;
  TemporalSmoother<Quaternion> buf_cameraNodeOrientation;
  TemporalSmoother<Vector3> buf_cameraNodePosition;
  TemporalSmoother<float> buf_cameraFOV;
  float buf_cameraNearCap;
  float buf_cameraFarCap;
  Quaternion fetchedbuf_cameraOrientation;
  Quaternion fetchedbuf_cameraNodeOrientation;
  Vector3 fetchedbuf_cameraNodePosition;
  float fetchedbuf_cameraFOV;
  float fetchedbuf_cameraNearCap;
  float fetchedbuf_cameraFarCap;

  int fetchedbuf_timeDelta;

  unsigned int lastBodyBallCollisionTime_ms;

  std::deque<Vector3> camPos;  // todo: circular buffer?

  std::unique_ptr<Referee> referee;

  std::shared_ptr<MenuTask> menuTask;

  std::shared_ptr<Scene3D> scene3D;

  boost::intrusive_ptr<Sound> crowd01;
  boost::intrusive_ptr<Sound> crowd02;
  boost::intrusive_ptr<Sound> chantSounds[3];
  boost::intrusive_ptr<Sound> goalMusic[2];
  std::vector<std::string> lazyChantPaths;
  std::string lazyGoalMusicPaths[2];
  unsigned long matchLastWebAudioGen = 0;
  unsigned long matchLazyPoll_ms = 0;
  MatchCommentary commentary;
  int activeChantIndex = -1;
  bool chantBurstActive = false;
  unsigned long chantStateUntil_ms = 0;
  float chantGain = 0.0f;

  std::vector<std::unique_ptr<ReplaySpatial>> replay;
  blunted::circular_buffer<ReplayBallTouchesNetFrame> replayBallTouchesNetFrames;
  bool resetNetting;
  bool nettingHasChanged;

  float excitement;
  float excitementEventBoost;
  int excitementEventTimer_ms;
  float crowdAmbientGain;
  float crowdReactionGain;

  Vector3 previousBallPos;

  float matchDurationMinutes;
  float matchDurationFactor;
  float matchTimeScale;

  std::map<Animation*, std::vector<Vector3>> animPositionCache;

  std::vector<Vector3> nettingMeshesSrc[2];
  std::vector<float*> nettingMeshes[2];

  // boost::intrusive_ptr<Light> lightTest[100];

  // todo: this is temporary
  bool _positionLogging;
  std::ofstream positionLogFile;

  // std::vector<MissingAnim> missingAnims;

  float matchDifficulty;

  FootballAcademyScenario academyScenario;
  GFootballRewardTracker academyRewardTracker;
  int academyGoals = 0;
  int academyAttempts = 0;
  float academyTotalReward = 0.0f;
  int academyResetCountdown_ms = 0;
  int academyOppPossession_ms = 0;
  bool academyPrevResetKey = false;

  int shotDramaTimer_ms = 0;
  int shotDramaDuration_ms = 1200;
  int shotDramaDefendingTeamID = -1;
  bool shotDramaSlowMoActive = false;
  bool shotDramaIsSavePhase = false;
  Vector3 shotDramaFocusPos = Vector3(0);

  float cameraShakeIntensity = 0.0f;
  int cameraShakeTimer_ms = 0;
  int cameraShakeDuration_ms = 1;
  int impactFreezeTimer_ms = 0;

  int prevPossessionTeamID = -1;
  unsigned long possessionChangeTime_ms = 0;
  float possessionChangeX = 0.0f;
  bool recentShotActive = false;
  unsigned long lastShotTime_ms = 0;
  unsigned long lastShotTriggerTime_ms = 0;
  int lastShotTeamID = -1;

  void BroadcastOnlineMatchSnapshot();
  void ApplyOnlineMatchSnapshot();
  int onlineSnapCounter_ = 0;
  uint32_t onlineLastAppliedSnapSeq_ = 0;
  int onlineLastSyncedScore_[2] = {0, 0};
  bool onlineHasAppliedFirstSnap_ = false;
  online::OnlineMatchSnapshot onlineCachedSnap_{};
  bool onlineWaitingKickoffSync_ = false;
  bool prevOnlineHost_ = false;
  bool onlinePausedBuffersDirty_ = false;
  bool onlinePausedFetchDirty_ = false;
  bool onlinePausedPutDirty_ = false;
};

#endif
