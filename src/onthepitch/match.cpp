#include "match.hpp"

#include <algorithm>
#include <random>

#include "../main.hpp"
#include "AIsupport/AIfunctions.hpp"
#include "base/geometry/triangle.hpp"
#include "base/log.hpp"
#include "data/json_mod_loader.hpp"
#include "managers/resourcemanagerpool.hpp"
#include "matchclock.hpp"
#include "matchduration.hpp"
#include "menu/pagefactory.hpp"
#include "menu/startmatch/loadingmatch.hpp"
#include "online/online_session.hpp"
#include "player/playerofficial.hpp"
#include "proceduralpitch.hpp"
#include "scene/objectfactory.hpp"
#include "scene/objects/light.hpp"
#include "scene/resources/soundbuffer.hpp"
#include "systems/audio/web_audio_lazy.hpp"
#include "systems/graphics/graphics_system.hpp"
#include "utils/directoryparser.hpp"
#include "utils/localization.hpp"
#include "utils/splitgeometry.hpp"

const unsigned int replaySize_ms = 10000;
const unsigned int camPosSize = 150;           // 180; //130
const float excitementEventDecayRate = 0.99f;  // per 10ms tick
const float crowdGainUpdateThreshold = 0.001f;

Match::Match(MatchData* matchData, const std::vector<IHIDevice*>& controllers)
    : matchData(matchData), controllers(controllers) {
  Log(e_Notice, "Match", "Match", "Starting Match");

  _positionLogging = false;

  // shared ptr to menutask, because menutask shouldn't die before match does
  menuTask = GetMenuTask();

  iterations.SetData(0);
  actualTime_ms = 0;
  buf_matchTime_ms = 0;
  buf_actualTime_ms = 0;
  goalScoredTimer = 0;

  replayState->dirty = false;

  resetNetting = false;
  nettingHasChanged = false;

  matchDurationMinutes = kDefaultMatchDurationMinutes;
  if (GetConfiguration()->Exists("match_duration_minutes")) {
    matchDurationMinutes =
        GetConfiguration()->GetReal("match_duration_minutes", kDefaultMatchDurationMinutes);
  } else {
    matchDurationMinutes = MatchDurationMinutesFromLegacySlider(
        GetConfiguration()->GetReal("match_duration", _default_MatchDuration));
  }
  matchDurationFactor = MatchDurationFactorFromMinutes(matchDurationMinutes);
  matchTimeScale = std::max(1.0f, GetConfiguration()->GetReal("menu_smoke_match_time_scale", 1.0f));
  matchDifficulty = GetConfiguration()->GetReal("match_difficulty", _default_Difficulty);

  Log(e_Notice, "Match", "Match", "Creating dynamicNode");

  dynamicNode = boost::intrusive_ptr<Node>(new Node("dynamicNode"));
  GetScene3D()->AddNode(dynamicNode);

  if (SuperDebug() || GetDebugMode() != e_DebugMode_Off) {
    Log(e_Notice, "Match", "Match", "Adding debugpilons");

    dynamicNode->AddObject(GetGreenDebugPilon());
    dynamicNode->AddObject(GetBlueDebugPilon());
    dynamicNode->AddObject(GetYellowDebugPilon());
    dynamicNode->AddObject(GetRedDebugPilon());
    dynamicNode->AddObject(GetSmallDebugCircle1());
    dynamicNode->AddObject(GetSmallDebugCircle2());
    dynamicNode->AddObject(GetLargeDebugCircle());
  }

  // ball

  Log(e_Notice, "Match", "Match", "Creating a ball");

  ball = std::make_unique<Ball>(this);

  // animation database

  Log(e_Notice, "Match", "Match", "Loading player animations");

  anims = std::shared_ptr<AnimCollection>(new AnimCollection(GetScene3D()));
  anims->Load("media/animations");

  // cache animation positions

  Log(e_Notice, "Match", "Match", "Caching animation positions");

  const std::vector<Animation*>& animationsTmp = anims->GetAnimations();
  for (unsigned int i = 0; i < animationsTmp.size(); i++) {
    std::vector<Vector3> positions;
    Animation* someAnim = animationsTmp.at(i);
    Quaternion dud;
    Vector3 position;
    // printf("name: %s\n", someAnim->GetName().c_str());
    for (int frame = 0; frame < someAnim->GetFrameCount(); frame++) {
      someAnim->GetKeyFrame("player", frame, dud, position, false, true);
      position.coords[2] = 0.0f;
      positions.push_back(position);
      // position.Print();
    }
    // printf("\n");
    animPositionCache.insert(std::pair<Animation*, std::vector<Vector3>>(someAnim, positions));
  }

  // full body model template

  Log(e_Notice, "Match", "Match", "Loading fullbody object");

  ObjectLoader loader;
  fullbodyNode = loader.LoadObject(GetScene3D(), "media/objects/players/fullbody.object");

  Log(e_Notice, "Match", "Match", "Fullbody object: getting vertex colors");

  GetVertexColors(colorCoords);

  designatedPossessionPlayer = 0;

  // teams

  Log(e_Notice, "Match", "Match", "Creating teams/players");

  assert(matchData != 0);

  teams[0] = nullptr;
  teams[1] = nullptr;
  teams[0] = std::make_unique<Team>(0, this, matchData->GetTeamData(0));
  teams[1] = std::make_unique<Team>(1, this, matchData->GetTeamData(1));
  // Home wears the chosen kit; away switches kits if auto (0) or clashes when auto-selected.
  const int homeKit = clamp(GetMenuTask()->GetTeamKitNum(0), 1, 3);
  const int awayKitPref = GetMenuTask()->GetTeamKitNum(1);
  int awayKit = awayKitPref == 0 ? 2 : clamp(awayKitPref, 1, 3);
  kitclash::Colour homeShirt, away1, away2;
  if (awayKitPref == 0 && teams[0]->GetShirtColour(homeKit, homeShirt)) {
    const bool hasAway1 = teams[1]->GetShirtColour(1, away1);
    const bool hasAway2 = teams[1]->GetShirtColour(2, away2);
    awayKit = kitclash::ChooseAwayKit(homeShirt, hasAway1 ? &away1 : nullptr,
                                      hasAway2 ? &away2 : nullptr, 2);
    Log(e_Notice, "Match", "Match", "Auto-selected away kit #" + int_to_str(awayKit));
  }
  teams[0]->SetInitialKitNumber(homeKit);
  teams[1]->SetInitialKitNumber(awayKit);
  teams[0]->InitPlayers(fullbodyNode, colorCoords);
  teams[1]->InitPlayers(fullbodyNode, colorCoords);

  std::vector<Player*> activePlayers;
  teams[0]->GetActivePlayers(activePlayers);
  designatedPossessionPlayer = activePlayers.at(0);
  ballRetainer = 0;

  // officials

  Log(e_Notice, "Match", "Match", "Creating referee/linesmen models");

  std::string kitFilename = "media/objects/players/textures/referee_kit.png";
  boost::intrusive_ptr<Resource<Surface>> kit = ResourceManagerPool::GetInstance()
                                                    .GetManager<Surface>(e_ResourceType_Surface)
                                                    ->Fetch(kitFilename);
  officials = std::make_unique<Officials>(this, fullbodyNode, colorCoords, kit, anims);

  dynamicNode->AddObject(officials->GetYellowCardGeom());
  dynamicNode->AddObject(officials->GetRedCardGeom());

  // camera

  Log(e_Notice, "Match", "Match", "Creating camera objects");

  camera = boost::static_pointer_cast<Camera>(
      ObjectFactory::GetInstance().CreateObject("camera", e_ObjectType_Camera));
  GetScene3D()->CreateSystemObjects(camera);
  camera->Init();

  audioReceiver = boost::static_pointer_cast<AudioReceiver>(
      ObjectFactory::GetInstance().CreateObject("audioreceiver", e_ObjectType_AudioReceiver));
  GetScene3D()->CreateSystemObjects(audioReceiver);
  audioReceiver->Init();

  camera->SetFOV(25);
  cameraNode = boost::intrusive_ptr<Node>(new Node("cameraNode"));
  cameraNode->AddObject(camera);
  cameraNode->AddObject(audioReceiver);
  cameraNode->SetPosition(Vector3(40, 0, 100));
  GetDynamicNode()->AddNode(cameraNode);

  cameraUserZoom = GetConfiguration()->GetReal("camera_zoom", _default_CameraZoom);
  cameraUserHeight = GetConfiguration()->GetReal("camera_height", _default_CameraHeight);
  cameraUserFOV = GetConfiguration()->GetReal("camera_fov", _default_CameraFOV);
  cameraUserAngleFactor =
      GetConfiguration()->GetReal("camera_anglefactor", _default_CameraAngleFactor);
  cameraType = clamp(GetConfiguration()->GetInt("camera_type", 0), 0,
                     static_cast<int>(e_CameraType::Count) - 1);
  cameraFollow = clamp(GetConfiguration()->GetInt("camera_follow", 0), 0, 1);

  autoUpdateIngameCamera = true;

  // stadium

  Log(e_Notice, "Match", "Match", "Loading stadium");

#ifdef GF_ANDROID_LITE
  std::string stadiumObjPath = "media/objects/stadiums/test/pitchonly.object";
#else
  const int stadiumChoice = clamp(GetConfiguration()->GetInt("match_stadium", 0), 0, 17);
  std::string stadiumObjPath = "media/objects/stadiums/champions/champions.object";
  if (SuperDebug() || stadiumChoice == 17) {
    stadiumObjPath = "media/objects/stadiums/test/pitchonly.object";
  } else if (stadiumChoice == 0) {
    stadiumObjPath = "media/objects/stadiums/ataturk/ataturk.object";
  } else if (stadiumChoice == 1) {
    stadiumObjPath = "media/objects/stadiums/kadikoy/kadikoy.object";
  } else if (stadiumChoice == 2) {
    stadiumObjPath = "media/objects/stadiums/aslantepe/aslantepe.object";
  }
#endif
  if (!std::filesystem::exists(stadiumObjPath))
    stadiumObjPath = "media/objects/stadiums/test/test.object";

  boost::intrusive_ptr<Node> tmpStadiumNode = loader.LoadObject(GetScene3D(), stadiumObjPath);
#ifndef GF_ANDROID_LITE
  if (stadiumChoice >= 3 && stadiumChoice <= 15 &&
      stadiumObjPath.find("champions.object") != std::string::npos) {
    ApplyStadiumTheme(tmpStadiumNode, stadiumChoice);
  }
#endif
  if (stadiumObjPath.find("pitchonly.object") == std::string::npos) {
    RandomizeAdboards(tmpStadiumNode);
  }
  std::list<boost::intrusive_ptr<Geometry>> stadiumGeoms;

  // split stadium geometry into multiple geometry objects, for more efficient culling
  tmpStadiumNode->GetObjects<Geometry>(e_ObjectType_Geometry, stadiumGeoms);
  assert(stadiumGeoms.size() != 0);

  stadiumNode = boost::intrusive_ptr<Node>(new Node("stadium"));

  std::list<boost::intrusive_ptr<Geometry>>::iterator iter = stadiumGeoms.begin();
  while (iter != stadiumGeoms.end()) {
#ifdef GF_ANDROID_LITE
    boost::intrusive_ptr<Node> tmpNode = SplitGeometry(GetScene3D(), *iter, 14.0f, true);
#else
    boost::intrusive_ptr<Node> tmpNode = SplitGeometry(GetScene3D(), *iter, 24);
#endif
    tmpNode->SetLocalMode(e_LocalMode_Absolute);
    stadiumNode->AddNode(tmpNode);

    iter++;
  }
  tmpStadiumNode->Exit();
  tmpStadiumNode.reset();

  stadiumNode->SetLocalMode(e_LocalMode_Absolute);
  GetScene3D()->AddNode(stadiumNode);

  // goal netting

  Log(e_Notice, "Match", "Match", "Preparing goal netting");

  goalsNode = loader.LoadObject(GetScene3D(), "media/objects/stadiums/goals.object");
  goalsNode->SetLocalMode(e_LocalMode_Absolute);
  GetScene3D()->AddNode(goalsNode);
  PrepareGoalNetting();

  // pitch

  Log(e_Notice, "Match", "Match", "Generating pitch");

#if defined(__ANDROID__) || defined(__EMSCRIPTEN__)
  GeneratePitch(1024, 512, 512, 256, 1024, 512);
#else
  if (IsReleaseVersion()) {
    GeneratePitch(2048, 1024, 1024, 512, 2048, 1024);
  } else {
    GeneratePitch(1024, 512, 1024, 512, 2048, 1024);
  }
#endif

  // sun & atmosphere

  Log(e_Notice, "Match", "Match", "Loading sun object");

  sunNode = loader.LoadObject(GetScene3D(), "media/objects/lighting/generic.object");
  GetDynamicNode()->AddNode(sunNode);
  matchTimeOfDay = clamp(GetConfiguration()->GetInt("match_timeofday", 0), 0, 2);
  matchWeather = clamp(GetConfiguration()->GetInt("match_weather", 0), 0, 2);
  SetMatchEnvironment(matchTimeOfDay, matchWeather);

  // human gamers

  Log(e_Notice, "Match", "Match", "Human gamer controller init");

  UpdateControllerSetup();

  // 12th man sound

  Log(e_Notice, "Match", "Match", "Loading crowd sounds");

  boost::intrusive_ptr<Resource<SoundBuffer>> soundBufferRes =
      ResourceManagerPool::GetInstance()
          .GetManager<SoundBuffer>(e_ResourceType_SoundBuffer)
          ->Fetch("media/sounds/crowd01.wav", true, true);
  crowd01 = boost::static_pointer_cast<Sound>(
      ObjectFactory::GetInstance().CreateObject("crowd01sound", e_ObjectType_Sound));
  GetScene3D()->CreateSystemObjects(crowd01);
  crowd01->SetSoundBuffer(soundBufferRes);
  crowd01->SetGain(0.0f);
  crowd01->SetLoop(true);
  crowd01->Poke(e_SystemType_Audio);
  GetScene3D()->AddObject(crowd01);

  soundBufferRes = ResourceManagerPool::GetInstance()
                       .GetManager<SoundBuffer>(e_ResourceType_SoundBuffer)
                       ->Fetch("media/sounds/crowd02.wav", true, true);
  crowd02 = boost::static_pointer_cast<Sound>(
      ObjectFactory::GetInstance().CreateObject("crowd02sound", e_ObjectType_Sound));
  GetScene3D()->CreateSystemObjects(crowd02);
  crowd02->SetSoundBuffer(soundBufferRes);
  crowd02->SetGain(0.0f);
  crowd02->SetLoop(true);
  crowd02->Poke(e_SystemType_Audio);
  GetScene3D()->AddObject(crowd02);

  // stadium chants & club goal celebration music
  activeChantIndex = -1;
  chantBurstActive = false;
  chantStateUntil_ms = 7500;
  chantGain = 0.0f;
  matchLastWebAudioGen = GetWebAudioReadyGeneration();
  matchLazyPoll_ms = 0;
#ifndef GF_ANDROID_LITE
  const bool isFbMatch =
      MatchCommentary::IsFenerbahceTeam(matchData->GetTeamData(0)) ||
      MatchCommentary::IsFenerbahceTeam(matchData->GetTeamData(1));
  const std::vector<std::string> chantPaths =
      MatchCommentary::ChantPathsForMatch(matchData->GetTeamData(0), matchData->GetTeamData(1));
  lazyChantPaths = chantPaths;
  std::vector<std::string> webPrefetchAudio;
  for (int i = 0; i < 3; i++) {
    const std::string& chantFile = chantPaths[i % chantPaths.size()];
    if (!std::filesystem::exists(chantFile)) {
      webPrefetchAudio.push_back(chantFile);
      continue;
    }
    auto chantRes = ResourceManagerPool::GetInstance()
                        .GetManager<SoundBuffer>(e_ResourceType_SoundBuffer)
                        ->Fetch(chantFile, true, true);
    chantSounds[i] = boost::static_pointer_cast<Sound>(
        ObjectFactory::GetInstance().CreateObject("chantsound" + int_to_str(i), e_ObjectType_Sound));
    GetScene3D()->CreateSystemObjects(chantSounds[i]);
    chantSounds[i]->SetSoundBuffer(chantRes);
    chantSounds[i]->SetRadius(5000.0f);
    chantSounds[i]->SetGain(0.0f);
    chantSounds[i]->SetLoop(true);
    GetScene3D()->AddObject(chantSounds[i]);
  }

  for (int t = 0; t < 2; t++) {
    const std::string goalPath = MatchCommentary::GoalMusicPathForTeam(matchData->GetTeamData(t));
    lazyGoalMusicPaths[t] = goalPath;
    if (!std::filesystem::exists(goalPath)) {
      webPrefetchAudio.push_back(goalPath);
      continue;
    }
    auto gRes = ResourceManagerPool::GetInstance()
                    .GetManager<SoundBuffer>(e_ResourceType_SoundBuffer)
                    ->Fetch(goalPath, true, true);
    goalMusic[t] = boost::static_pointer_cast<Sound>(
        ObjectFactory::GetInstance().CreateObject("goalmusic" + int_to_str(t), e_ObjectType_Sound));
    GetScene3D()->CreateSystemObjects(goalMusic[t]);
    goalMusic[t]->SetSoundBuffer(gRes);
    goalMusic[t]->SetRadius(5000.0f);
    goalMusic[t]->SetGain(0.0f);
    goalMusic[t]->SetLoop(false);
    GetScene3D()->AddObject(goalMusic[t]);
  }
  if (!webPrefetchAudio.empty()) {
    PrefetchWebAudioPaths(webPrefetchAudio);
  }
  matchLastWebAudioGen = GetWebAudioReadyGeneration();
  matchLazyPoll_ms = 0;

  commentary.Init(GetScene3D(), isFbMatch, matchData->GetTeamData(0), matchData->GetTeamData(1));
#endif

  // match params

  matchTime_ms = 0;
  matchTimeExact_ms = 0.0;
  pause = false;
  inPlay = false;
  inSetPiece = false;
  goalScored = false;
  ballIsInGoal = false;
  lastGoalTeamID = 0;
  for (unsigned int i = 0; i < e_TouchType_SIZE; i++) {
    lastTouchTeamIDs[i] = -1;
  }
  lastTouchTeamID = -1;
  lastGoalScorer = 0;
  bestPossessionTeamID = -1;
  SetMatchPhase(e_MatchPhase_PreMatch);

  const int gameSpeed = clamp(GetConfiguration()->GetInt("match_game_speed", 0), -2, 2);
  if (Scheduler* sched = GetScheduler()) {
    sched->SetTaskSequenceTime("game", clamp(10 - gameSpeed, 8, 12));
  }

  gameSequenceInfo = GetScheduler()->GetTaskSequenceInfo("game");

  previousProcessTime_ms =
      EnvironmentManager::GetInstance().GetTime_ms() - gameSequenceInfo.startTime_ms;
  previousPutTime_ms =
      EnvironmentManager::GetInstance().GetTime_ms() - gameSequenceInfo.startTime_ms;
  timeSincePreviousProcess_ms = 0;
  timeSincePreviousPut_ms = 0;

  // everybody hates him, this poor bloke

  Log(e_Notice, "Match", "Match", "Creating referee functionality");

  referee = std::make_unique<Referee>(this);

  // GUI

  Log(e_Notice, "Match", "Match", "Creating GUI elements");

  Gui2Root* root = menuTask->GetWindowManager()->GetRoot();

  radar = std::make_unique<Gui2Radar>(
      menuTask->GetWindowManager(), "game_radar", 38, 78, 24, 18, this,
      matchData->GetTeamData(0)->GetColor1(), matchData->GetTeamData(0)->GetColor2(),
      matchData->GetTeamData(1)->GetColor1(), matchData->GetTeamData(1)->GetColor2());
  root->AddView(radar.get());
  if (GetConfiguration()->GetInt("hud_radar_mode", 0) != 2) {
    radar->Show();
  } else {
    radar->Hide();
  }

  tacticsDebug = nullptr;
  if (1 == 2) {
    tacticsDebug = std::make_unique<Gui2TacticsDebug>(menuTask->GetWindowManager(),
                                                      "game_tacticsdebug", 22, 1.3f, 56, 26, this);
    root->AddView(tacticsDebug.get());
    tacticsDebug->Show();

    const TeamTactics& tactics = matchData->GetTeamData(0)->GetTactics();
    const map_Properties* userMods = tactics.userProperties.GetProperties();
    map_Properties::const_iterator tacIter = userMods->begin();
    int i = 0;
    while (tacIter != userMods->end()) {
      printf("adding tactical debug item %s (%s)\n", (*tacIter).first.c_str(),
             (*tacIter).second.c_str());
      Vector3 color(sin(i * 0.7f) * 0.5 + 0.5, cos(i * 0.9f) * 0.5 + 0.5,
                    sin(i * 1.1f) * 0.5 + 0.5);
      color = color.GetNormalized(0) * 255;
      color = color * 0.7f + Vector3(255, 255, 255) * 0.3f;
      Vector3 color1 = color * 0.6f;
      Vector3 color2 = color * 0.4f;
      Vector3 color3 = color * 1.0f;
      tacticsDebug->AddEntry((*tacIter).first, color1, color2, color3);
      tacIter++;
      i++;
    }
    tacticsDebug->Redraw();
  }

  scoreboard = std::make_unique<Gui2ScoreBoard>(menuTask->GetWindowManager(), this);
  root->AddView(scoreboard.get());
  if (GetConfiguration()->GetBool("hud_scoreboard", true)) {
    scoreboard->Show();
  } else {
    scoreboard->Hide();
  }

  if (online::OnlineSession::GetInstance().IsInOnlineMatch()) {
    int savedScore0 = 0;
    int savedScore1 = 0;
    int64_t savedTimeMs = 0;
    int savedPhase = 0;
    if (online::OnlineSession::GetInstance().GetPendingRestoreMatchState(
            savedScore0, savedScore1, savedTimeMs, savedPhase)) {
      const int safeS0 = std::max(0, savedScore0);
      const int safeS1 = std::max(0, savedScore1);
      if (this->matchData) {
        this->matchData->SetGoalCount(0, safeS0);
        this->matchData->SetGoalCount(1, safeS1);
      }
      scoreboard->SetGoalCount(0, safeS0);
      scoreboard->SetGoalCount(1, safeS1);
      onlineLastSyncedScore_[0] = safeS0;
      onlineLastSyncedScore_[1] = safeS1;
      SetMatchPhase(static_cast<e_MatchPhase>(
          clamp(savedPhase, 0, static_cast<int>(e_MatchPhase_Penalties))));
      matchTime_ms = static_cast<unsigned long>(std::max<int64_t>(0, savedTimeMs));
      matchTimeExact_ms = static_cast<double>(matchTime_ms);
      if (savedTimeMs > 0 && referee) {
        referee->ClearBufferForAcademy();
      }
    }
  }

  playerHUD = std::make_unique<Gui2PlayerHUD>(menuTask->GetWindowManager(), this);
  root->AddView(playerHUD.get());
  playerHUD->Show();

  statsOverlay = std::make_unique<Gui2StatsOverlay>(menuTask->GetWindowManager(), this);
  root->AddView(statsOverlay.get());
  statsOverlay->Hide();

  messageCaption =
      std::make_unique<Gui2Caption>(menuTask->GetWindowManager(), "game_messages", 0, 0, 80, 4, "");
  messageCaption->SetColor(Vector3(255, 255, 255));
  messageCaption->SetOutlineColor(Vector3(0, 0, 0));
  messageCaption->SetTransparency(0.0f);
  root->AddView(messageCaption.get());
  messageCaption->Hide();
  messageCaptionRemoveTime_ms = 0;

  const std::string academyKey = GetConfiguration()->Get("academy_scenario", "");
  const FootballAcademyScenarioId academyId = ParseAcademyScenarioKey(academyKey);
  if (academyId != FootballAcademyScenarioId::None) {
    academyHUD = std::make_unique<Gui2AcademyHUD>(menuTask->GetWindowManager());
    root->AddView(academyHUD.get());
    ApplyAcademyScenario(academyId);
    if (GetConfiguration()->Exists("academy_with_gk")) {
      SetAcademyGoalkeeper(GetConfiguration()->GetBool("academy_with_gk", true));
    }
  }

  // for usage in destructor
  scene3D = GetScene3D();

  // replays

  Log(e_Notice, "Match", "Match", "Initialising replay data array");

  std::list<boost::intrusive_ptr<Spatial>> spatials;
  GetReplaySpatials(spatials);

  std::list<boost::intrusive_ptr<Spatial>>::iterator spatialIter = spatials.begin();
  while (spatialIter != spatials.end()) {
    auto spatial = std::make_unique<ReplaySpatial>(GetReplaySize_ms() / 10);
    spatial->spatial = *spatialIter;
    replay.push_back(std::move(spatial));
    spatialIter++;
  }
  replayBallTouchesNetFrames =
      blunted::circular_buffer<ReplayBallTouchesNetFrame>(GetReplaySize_ms() / 10);

  excitement = 0.0f;
  excitementEventBoost = 0.0f;
  excitementEventTimer_ms = 0;
  crowdAmbientGain = 0.0f;
  crowdReactionGain = 0.0f;

  lastBodyBallCollisionTime_ms = 0;
  recentShotActive = false;
  lastShotTriggerTime_ms = 0;
  ClearShotDrama();

  gameOver = false;
  gameOverSignalled = false;

  possessionSideHistory = std::make_unique<ValueHistory<float>>(6000);

  Log(e_Notice, "Match", "Match", "Done creating match!");

  // light test

  int maxTestLights = 0;
  if (maxTestLights > 0) {
    std::vector<boost::intrusive_ptr<Light>> lightTest(maxTestLights);
    for (int li = 0; li < maxTestLights; li++) {
      lightTest[li] = boost::static_pointer_cast<Light>(ObjectFactory::GetInstance().CreateObject(
          "testLight #" + int_to_str(li), e_ObjectType_Light));
      scene3D->CreateSystemObjects(lightTest[li]);
      lightTest[li]->SetShadow(false);
      lightTest[li]->SetType(e_LightType_Point);
      lightTest[li]->SetColor(Vector3(sin(li) * 0.5f + 0.5f, sin(li + 0.66f * pi) * 0.5f + 0.5f,
                                      sin(li * 1.33f * pi) * 0.5f + 0.5f));
      lightTest[li]->SetPosition(Vector3(sin(li / (float)maxTestLights * 2 * pi) * 40,
                                         cos(li / (float)maxTestLights * 2 * pi) * 30, 0.5f));
      lightTest[li]->SetRadius(8.0f);
      scene3D->AddObject(lightTest[li]);
    }
  }

  if (_positionLogging)
    positionLogFile.open("positions.log", std::ios::out);

  if (Scheduler* sched = GetScheduler()) {
    sched->ResetTaskSequenceTime("game");
  }

  if (Verbose())
    printf("ready..\n");
  sig_OnCreatedMatch(this);
  if (Verbose())
    printf("set..\n");
  if (auto* loadingMatchPage = dynamic_cast<LoadingMatchPage*>(
          menuTask->GetWindowManager()->GetPageFactory()->GetMostRecentlyCreatedPage())) {
    loadingMatchPage->Close();
  }
  if (Verbose())
    printf("loadingmatchpage closed\n");

  auto& onlineSess = online::OnlineSession::GetInstance();
  if (onlineSess.IsInOnlineMatch()) {
    prevOnlineHost_ = onlineSess.IsHost();
    onlineSess.NotifyMatchSceneLoaded();
    onlinePausedBuffersDirty_ = true;
    const auto rm = onlineSess.GetCurrentRoom();
    if (rm.roomId != "smoke_room" && !onlineSess.IsRemoteMatchSceneReady()) {
      onlineWaitingKickoffSync_ = true;
      Pause(true);
      SpamMessage(TR("online_waiting_opponent_load"), 8000);
    }
  }
}

Match::~Match() {}

void Match::Exit() {
  online::OnlineSession::GetInstance().OnMatchEnded();
  if (Verbose())
    printf("exiting match.. ");

  if (Verbose())
    printf("\nscene3D tree before match Exit():\n");
  if (Verbose())
    scene3D->PrintTree();

  possessionSideHistory.reset();

  anims.reset();
  teams[0]->Exit();
  teams[1]->Exit();
  teams[0].reset();
  teams[1].reset();
  officials.reset();
  ball.reset();
  referee.reset();
  if (menuTask && menuTask->GetMatchData() == matchData) {
    menuTask->SetMatchData(nullptr);
  }
  delete matchData;

  mentalImages.clear();

  fullbodyNode->Exit();

  fullbodyNode.reset();

  // Exit() removes messageCaption from the GUI view tree (root) and cleans up
  // its own children; reset() then deletes the Gui2Caption exactly once.
  // Without this, root's cascading Exit() (triggered below by menuTask.reset())
  // would delete it first, leaving this unique_ptr dangling and causing a
  // heap-use-after-free when Match's destructor runs.
  messageCaption->Exit();
  messageCaption.reset();

  // remove, don't delete, because main.cpp is owner
  if (SuperDebug() || GetDebugMode() != e_DebugMode_Off) {
    GetDynamicNode()->RemoveObject(GetGreenDebugPilon());
    GetDynamicNode()->RemoveObject(GetBlueDebugPilon());
    GetDynamicNode()->RemoveObject(GetYellowDebugPilon());
    GetDynamicNode()->RemoveObject(GetRedDebugPilon());
    GetDynamicNode()->RemoveObject(GetSmallDebugCircle1());
    GetDynamicNode()->RemoveObject(GetSmallDebugCircle2());
    GetDynamicNode()->RemoveObject(GetLargeDebugCircle());
  }

  ClearShotDrama();
  if (Scheduler* sched = GetScheduler()) {
    sched->ResetTaskSequenceTime("game");
  }

  scene3D->DeleteNode(GetDynamicNode());
  scene3D->DeleteNode(stadiumNode);
  scene3D->DeleteNode(goalsNode);

  audioReceiver.reset();

  if (crowd01) {
    crowd01->SetLoop(false);
    crowd01->SetGain(0.0f);
    scene3D->DeleteObject(crowd01);
  }
  if (crowd02) {
    crowd02->SetLoop(false);
    crowd02->SetGain(0.0f);
    scene3D->DeleteObject(crowd02);
  }
  for (int i = 0; i < 3; i++) {
    if (chantSounds[i]) {
      chantSounds[i]->SetLoop(false);
      chantSounds[i]->SetGain(0.0f);
      scene3D->DeleteObject(chantSounds[i]);
      chantSounds[i].reset();
    }
  }
  for (int t = 0; t < 2; t++) {
    if (goalMusic[t]) {
      goalMusic[t]->SetLoop(false);
      goalMusic[t]->SetGain(0.0f);
      scene3D->DeleteObject(goalMusic[t]);
      goalMusic[t].reset();
    }
  }
  commentary.Exit();

  radar->Exit();
  radar.reset();
  if (playerHUD) {
    playerHUD->Exit();
    playerHUD.reset();
  }
  if (academyHUD) {
    academyHUD->Exit();
    academyHUD.reset();
  }
  if (tacticsDebug) {
    tacticsDebug->Exit();
    tacticsDebug.reset();
  }

  scoreboard->Exit();
  scoreboard.reset();

  statsOverlay->Exit();
  statsOverlay.reset();

  animPositionCache.clear();

  menuTask.reset();
  if (Verbose())
    printf("remaining tree (should be none):\n");
  if (Verbose())
    scene3D->PrintTree();
  if (Verbose())
    printf("done printing\n");

  if (Verbose())
    printf("done\n");

  /*
    if (missingAnims.size() > 0) {
      printf("*** MISSING ANIMS ***\n");
      std::sort(missingAnims.begin(), missingAnims.end());
      for (unsigned int i = 0; i < missingAnims.size(); i++) {
        //printf("[%i times] dir %f, %f, %f; velo %i; bodydir(abs) %f, %f, %f\n",
    missingAnims.at(i).timesMissed, missingAnims.at(i).outgoingDirection.coords[0],
    missingAnims.at(i).outgoingDirection.coords[1], missingAnims.at(i).outgoingDirection.coords[2],
    missingAnims.at(i).outgoingVelocity, missingAnims.at(i).outgoingBodyDirectionAbs.coords[0],
    missingAnims.at(i).outgoingBodyDirectionAbs.coords[1],
    missingAnims.at(i).outgoingBodyDirectionAbs.coords[2]); printf("[%i times] dir %i; velo %i;
    bodydir(rel) %i; average difference: %i\n", missingAnims.at(i).timesMissed,
    int(round(missingAnims.at(i).outgoingDirection.GetAngle2D(Vector3(0, -1, 0)) / pi * 180.0f)),
    missingAnims.at(i).outgoingVelocity,
    int(round(missingAnims.at(i).outgoingBodyDirection.GetAngle2D(Vector3(0, -1, 0)) / pi *
    180.0f)), int(round(missingAnims.at(i).angleDifference / pi * 180.0f)));
      }
      printf("*********************\n");
      missingAnims.clear();
    }
  */

  if (_positionLogging)
    positionLogFile.close();

  sig_OnExitedMatch(this);
}

void Match::SetMatchEnvironment(int timeOfDay, int weather) {
  matchTimeOfDay = clamp(timeOfDay, 0, 2);
  matchWeather = clamp(weather, 0, 2);

  AtmosphereParams atmo;
  Vector3 sunPos(-0.75f, -0.55f, 1.35f);
  Vector3 sunColor(0.96f, 0.94f, 0.88f);

  if (matchTimeOfDay == 1) {
    // Sunset / Golden Hour
    sunPos = Vector3(-1.10f, -0.65f, 0.56f);
    sunColor = Vector3(1.14f, 0.76f, 0.50f);
    atmo.skyColor = Vector3(0.72f, 0.44f, 0.34f);
    atmo.skyAmbient = Vector3(0.72f, 0.54f, 0.60f);
    atmo.groundAmbient = Vector3(0.22f, 0.22f, 0.14f);
    atmo.ambientIntensity = 0.23f;
    atmo.fogDensity = 0.07f;
    atmo.exposure = 0.98f;
    atmo.saturationBoost = 1.06f;
    atmo.nightFactor = 0.15f;
  } else if (matchTimeOfDay == 2) {
    // Night (Stadium Floodlights)
    sunPos = Vector3(-0.45f, -0.60f, 1.45f);
    sunColor = Vector3(0.96f, 0.99f, 1.08f);
    atmo.skyColor = Vector3(0.03f, 0.05f, 0.10f);
    atmo.skyAmbient = Vector3(0.26f, 0.36f, 0.56f);
    atmo.groundAmbient = Vector3(0.12f, 0.18f, 0.15f);
    atmo.ambientIntensity = 0.24f;
    atmo.fogDensity = 0.05f;
    atmo.exposure = 1.02f;
    atmo.saturationBoost = 1.04f;
    atmo.nightFactor = 1.0f;
  } else {
    // Broadcast Day
    sunPos = Vector3(-0.75f, -0.55f, 1.35f);
    sunColor = Vector3(1.02f, 0.98f, 0.90f);
    atmo.skyColor = Vector3(0.46f, 0.66f, 0.90f);
    atmo.skyAmbient = Vector3(0.62f, 0.76f, 0.96f);
    atmo.groundAmbient = Vector3(0.18f, 0.28f, 0.18f);
    atmo.ambientIntensity = 0.22f;
    atmo.fogDensity = 0.035f;
    atmo.exposure = 0.96f;
    atmo.saturationBoost = 1.04f;
    atmo.nightFactor = 0.0f;
  }

  Vector3 wind(0.0f, 0.0f, 0.0f);
  float wetness = 0.0f;
  if (matchWeather == 1) {
    // Overcast / Cloudy
    sunColor *= 0.78f;
    if (matchTimeOfDay != 2) {
      atmo.skyColor = atmo.skyColor * 0.45f + Vector3(0.46f, 0.51f, 0.58f) * 0.55f;
    } else {
      atmo.skyColor = Vector3(0.05f, 0.07f, 0.12f);
    }
    atmo.ambientIntensity += 0.06f;
    atmo.fogDensity += 0.05f;
    atmo.saturationBoost *= 0.92f;
    wind = Vector3(1.5f, 0.7f, 0.0f);
    wetness = 0.08f;
  } else if (matchWeather == 2) {
    // Rainy
    sunColor *= 0.68f;
    if (matchTimeOfDay != 2) {
      atmo.skyColor = atmo.skyColor * 0.35f + Vector3(0.36f, 0.43f, 0.52f) * 0.65f;
    } else {
      atmo.skyColor = Vector3(0.04f, 0.06f, 0.11f);
    }
    atmo.ambientIntensity += 0.05f;
    atmo.fogDensity += 0.08f;
    atmo.saturationBoost *= 0.90f;
    atmo.pitchWetness = 0.85f;
    atmo.rainStrength = 1.0f;
    wind = Vector3(3.2f, 1.8f, 0.0f);
    wetness = 0.80f;
  }

  sunPos.Normalize();
  if (sunNode && sunNode->GetObject("sun")) {
    sunNode->GetObject("sun")->SetPosition(sunPos * 10000.0f);
    boost::static_pointer_cast<Light>(sunNode->GetObject("sun"))->SetRadius(1000000.0f);
    boost::static_pointer_cast<Light>(sunNode->GetObject("sun"))->SetColor(sunColor);
  }

  if (ball) {
    ball->SetWeather(wind, wetness);
  }

  const int pcfSamples = clamp(GetConfiguration()->GetInt("graphics_shadow_pcf_samples", 8), 4, 16);
  const bool shadowsOn = GetConfiguration()->GetBool("graphics_shadows", true);
  atmo.shadowsEnabled = shadowsOn ? 1.0f : 0.0f;
  atmo.shadowPcfSamples = pcfSamples;

  const bool ssaoOn = GetConfiguration()->GetBool("graphics_ssao", true);
  const int ssaoSamples = clamp(GetConfiguration()->GetInt("graphics_ssao_samples", 12), 0, 32);
  atmo.ssaoSampleCount = ssaoOn ? ssaoSamples : 0;
  atmo.ssaoStrength = (ssaoOn && ssaoSamples > 0) ? 0.85f : 0.0f;

  const bool bloomOn = GetConfiguration()->GetBool("graphics_bloom", true);
  const int bloomQual = clamp(GetConfiguration()->GetInt("graphics_bloom_quality", 1), 0, 2);
  atmo.bloomQuality = bloomOn ? bloomQual : 0;
  atmo.bloomStrength =
      (!bloomOn || bloomQual <= 0) ? 0.0f : ((bloomQual >= 2) ? 0.12f : 0.08f);

  atmo.fxaaEnabled = GetConfiguration()->GetBool("graphics_fxaa", true) ? 1.0f : 0.0f;
  atmo.sharpenStrength = GetConfiguration()->GetBool("graphics_sharpen", true) ? 0.72f : 0.0f;
  atmo.exposure *= clamp(GetConfiguration()->GetReal("graphics_gamma", 1.0f), 0.70f, 1.40f);

  auto normClubColor = [](const Vector3& raw, const Vector3& fallback) {
    Vector3 c(clamp(raw.coords[0] / 255.0f, 0.0f, 1.0f),
              clamp(raw.coords[1] / 255.0f, 0.0f, 1.0f),
              clamp(raw.coords[2] / 255.0f, 0.0f, 1.0f));
    if (c.GetLength() < 0.12f)
      c = fallback;
    return c;
  };
  if (GetConfiguration()->GetBool("match_colored_nets", true)) {
    if (matchData && matchData->GetTeamData(0) && matchData->GetTeamData(1)) {
      atmo.homeNetColor1 = normClubColor(matchData->GetTeamData(0)->GetColor1(), Vector3(0.95f, 0.80f, 0.12f));
      atmo.homeNetColor2 = normClubColor(matchData->GetTeamData(0)->GetColor2(), Vector3(0.10f, 0.25f, 0.65f));
      atmo.awayNetColor1 = normClubColor(matchData->GetTeamData(1)->GetColor1(), Vector3(0.88f, 0.16f, 0.18f));
      atmo.awayNetColor2 = normClubColor(matchData->GetTeamData(1)->GetColor2(), Vector3(0.94f, 0.96f, 0.98f));
    }
  } else {
    const Vector3 white1(0.95f, 0.96f, 0.98f);
    const Vector3 white2(0.84f, 0.87f, 0.90f);
    atmo.homeNetColor1 = white1;
    atmo.homeNetColor2 = white2;
    atmo.awayNetColor1 = white1;
    atmo.awayNetColor2 = white2;
  }
  atmo.choreoPulse =
      (!IsAcademyMode() && GetConfiguration()->GetBool("match_choreo_enabled", true)) ? 1.0f : 0.0f;

  if (GetGraphicsSystem() && GetGraphicsSystem()->GetRenderer3D()) {
    GetGraphicsSystem()->GetRenderer3D()->SetAtmosphereParams(atmo);
  }
}

bool Match::IsAcademyLazyPlayer(const Player* p) const {
  if (!IsAcademyMode() || !p || p->GetTeamID() != 1)
    return false;
  return academyScenario.lazyOpponents || academyScenario.defendersCount == 0;
}

GFootballObservation Match::GetAcademyObservation() const {
  GFootballObservation obs;
  if (ball) {
    obs.ballPosition = ball->Predict(0);
    obs.ballVelocity = ball->GetMovement();
  }
  obs.attackProgress = academyRewardTracker.GetBestProgress();
  obs.currentReward = academyRewardTracker.GetEpisodeReward();
  obs.totalReward = academyTotalReward;
  obs.activeHomePlayers = teams[0] ? teams[0]->GetActivePlayerCount() : 0;
  obs.activeAwayPlayers = teams[1] ? teams[1]->GetActivePlayerCount() : 0;
  obs.goalsScored = academyGoals;
  obs.attempts = academyAttempts;
  return obs;
}

void Match::ApplyAcademyScenario(FootballAcademyScenarioId id) {
  academyScenario = BuildAcademyScenario(id, pitchHalfW, pitchHalfH);
  academyWithKeeper = ScenarioHasGoalkeeper(academyScenario);
  academyGoals = 0;
  academyAttempts = 0;
  academyTotalReward = 0.0f;
  ResetAcademyScenario();
}

void Match::SetAcademyGoalkeeper(bool enabled) {
  if (!IsAcademyMode())
    return;
  academyWithKeeper = enabled;
  SetAcademyGoalkeeperEnabled(academyScenario, enabled, pitchHalfW, pitchHalfH);
  GetConfiguration()->SetBool("academy_with_gk", enabled);
  ResetAcademyScenario();
  SpamMessage(enabled ? TR("academy_gk_msg_on") : TR("academy_gk_msg_off"), 1800);
}

void Match::ToggleAcademyGoalkeeper() {
  SetAcademyGoalkeeper(!academyWithKeeper.load());
}

void Match::RequestAcademyGoalkeeperToggle() {
  pendingAcademyGkToggle.store(true);
}

void Match::ResetAcademyScenario() {
  if (!IsAcademyMode())
    return;

  academyResetCountdown_ms = 0;
  academyOppPossession_ms = 0;
  goalScored = false;
  ballIsInGoal = false;
  ballRetainer = nullptr;
  goalScoredTimer = 0;
  inSetPiece = false;
  inPlay = true;
  SetMatchPhase(e_MatchPhase_1stHalf);

  if (referee) {
    referee->ClearBufferForAcademy();
  }

  // Ensure a human controller is always assigned to Home during Academy drills.
  if (teams[0]->GetHumanGamerCount() == 0 && !controllers.empty()) {
    IHIDevice* chosen = nullptr;
    for (IHIDevice* dev : controllers) {
      if (dev && dev->GetDeviceType() == e_HIDeviceType_Keyboard) {
        chosen = dev;
        break;
      }
    }
    if (!chosen)
      chosen = controllers.front();
    if (chosen)
      teams[0]->AddHumanGamer(chosen, e_PlayerColor_Green);
  }

  teams[0]->ApplyAcademyLineup(academyScenario.homeSpawns, fullbodyNode, colorCoords);
  teams[1]->ApplyAcademyLineup(academyScenario.awaySpawns, fullbodyNode, colorCoords);

  teams[0]->ResetSituation(academyScenario.ballPosition);
  teams[1]->ResetSituation(academyScenario.ballPosition);

  // Re-place exact scenario positions after ResetSituation clears momentum/state.
  teams[0]->ApplyAcademyLineup(academyScenario.homeSpawns, fullbodyNode, colorCoords);
  teams[1]->ApplyAcademyLineup(academyScenario.awaySpawns, fullbodyNode, colorCoords);

  if (ball) {
    ball->SetPosition(academyScenario.ballPosition);
    ball->SetMomentum(academyScenario.ballVelocity);
    if (GetConfiguration()->GetBool("menu_smoke_academy_shot", false)) {
      ball->SetMomentum(Vector3(24.0f, 0.0f, 1.2f));
    }
    ball->SetRotation(Vector3(0, 0, 0), 1.0f);
    ball->CalculatePrediction();
  }

  teams[0]->UpdatePossessionStats();
  teams[1]->UpdatePossessionStats();
  if (!mentalImages.empty())
    UpdateLatestMentalImageBallPredictions();

  designatedPossessionPlayer = teams[0]->GetDesignatedTeamPossessionPlayer();
  academyRewardTracker.Reset(academyScenario.ballPosition, pitchHalfW);

  {
    std::lock_guard<std::mutex> lock(hudRequestMutex);
    hudAcademyGoals = academyGoals;
    hudAcademyAttempts = academyAttempts;
    hudAcademyReward = academyRewardTracker.GetEpisodeReward();
    hudAcademyProgress = academyRewardTracker.GetBestProgress();
  }

  camPos.clear();
  SetAutoUpdateIngameCamera(true);
  SpamMessage(TR(academyScenario.titleLocaleKey), 2200);
}

void Match::SetRandomSunParams() {
  if (Verbose())
    printf("setting random sun params\n");

  SetMatchEnvironment(matchTimeOfDay, matchWeather);

  if (!sunNode || !sunNode->GetObject("sun"))
    return;

  float baseZ = (matchTimeOfDay == 1) ? 0.56f : (matchTimeOfDay == 2) ? 1.45f : 1.35f;
  Vector3 sunPos = Vector3(clamp(random(-1.4f, 1.4f), -1.0f, 1.0f),
                           clamp(random(-1.4f, -0.2f), -1.0f, -0.2f), baseZ);
  sunPos.Normalize();
  sunNode->GetObject("sun")->SetPosition(sunPos * 10000.0f);
}

void Match::ApplyStadiumTheme(boost::intrusive_ptr<Node> stadiumNode, int stadiumChoice) {
  static const char* kThemeSlugs[13] = {
      "tupras",        "paparapark",  "bernabeu",    "campnou",     "metropolitano",
      "oldtrafford",   "anfield",     "etihad",      "emirates",    "allianz",
      "signaliduna",   "sansiro",     "parcdesprinces",
  };
  const int themeIdx = stadiumChoice - 3;
  if (themeIdx < 0 || themeIdx >= 13 || !stadiumNode)
    return;

  const std::string baseDir = std::string("media/objects/stadiums/themes/") + kThemeSlugs[themeIdx] + "/";
  auto surfaceMgr = ResourceManagerPool::GetInstance().GetManager<Surface>(e_ResourceType_Surface);
  auto loadIfPresent = [&](const std::string& file) -> boost::intrusive_ptr<Resource<Surface>> {
    const std::string path = baseDir + file;
    if (std::filesystem::exists(path))
      return surfaceMgr->Fetch(path);
    return boost::intrusive_ptr<Resource<Surface>>();
  };

  boost::intrusive_ptr<Resource<Surface>> floor01Tex = loadIfPresent("floor01wall.ktx2");
  boost::intrusive_ptr<Resource<Surface>> floor02Tex = loadIfPresent("floor02wall.ktx2");
  boost::intrusive_ptr<Resource<Surface>> adboardTex = loadIfPresent("adboard.ktx2");
  boost::intrusive_ptr<Resource<Surface>> apronTex = loadIfPresent("apron.ktx2");

  std::list<boost::intrusive_ptr<Geometry>> stadiumGeoms;
  stadiumNode->GetObjects<Geometry>(e_ObjectType_Geometry, stadiumGeoms, true);
  for (auto& geomObject : stadiumGeoms) {
    if (!geomObject)
      continue;
    boost::intrusive_ptr<Resource<GeometryData>> geomData = geomObject->GetGeometryData();
    geomData->resourceMutex.lock();
    std::vector<MaterializedTriangleMesh>& tmesh = geomData->GetResource()->GetTriangleMeshesRef();
    bool changed = false;
    for (unsigned int i = 0; i < tmesh.size(); i++) {
      if (!tmesh.at(i).material.diffuseTexture)
        continue;
      const std::string ident = tmesh.at(i).material.diffuseTexture->GetIdentString();
      if (floor01Tex && ident.find("floor01wall") != std::string::npos) {
        tmesh.at(i).material.diffuseTexture = floor01Tex;
        changed = true;
      } else if (floor02Tex && ident.find("floor02wall") != std::string::npos) {
        tmesh.at(i).material.diffuseTexture = floor02Tex;
        changed = true;
      } else if (adboardTex && ident.find("adboard") != std::string::npos) {
        tmesh.at(i).material.diffuseTexture = adboardTex;
        changed = true;
      } else if (apronTex && ident.find("apron") != std::string::npos) {
        tmesh.at(i).material.diffuseTexture = apronTex;
        changed = true;
      }
    }
    geomData->resourceMutex.unlock();
    if (changed)
      geomObject->OnUpdateGeometryData();
  }
}

void Match::RandomizeAdboards(boost::intrusive_ptr<Node> stadiumNode) {
  if (Verbose())
    printf("randomizing adboards..\n");

  // collect texture files

  DirectoryParser parser;
  std::vector<std::string> files;
  parser.Parse("media/textures/adboards/memes", "ktx2", files, false);
  if (files.empty())
    parser.Parse("media/textures/adboards/memes", "png", files, false);

  std::vector<boost::intrusive_ptr<Resource<Surface>>> adboardSurfaces;
  for (unsigned int i = 0; i < files.size(); i++) {
    Log(e_Notice, "Match", "RandomizeAdboards", "loading adboard file " + files.at(i));
    adboardSurfaces.push_back(ResourceManagerPool::GetInstance()
                                  .GetManager<Surface>(e_ResourceType_Surface)
                                  ->Fetch(files.at(i)));
  }
  if (Verbose())
    printf("%zu adboards loaded (out of %zu files)\n", adboardSurfaces.size(), files.size());
  if (adboardSurfaces.empty())
    return;

  // Deal a shuffled rotation so every design is used before one repeats.
  std::mt19937 adboardRandom(std::random_device{}());
  std::shuffle(adboardSurfaces.begin(), adboardSurfaces.end(), adboardRandom);
  size_t nextAdboard = 0;

  // collect adboard geoms

  std::list<boost::intrusive_ptr<Geometry>> stadiumGeoms;
  stadiumNode->GetObjects<Geometry>(e_ObjectType_Geometry, stadiumGeoms, true);
  if (Verbose())
    printf("number of stadium objects: %zu\n", stadiumGeoms.size());

  // replace

  std::list<boost::intrusive_ptr<Geometry>>::const_iterator stadiumGeomsIter = stadiumGeoms.begin();
  while (stadiumGeomsIter != stadiumGeoms.end()) {
    boost::intrusive_ptr<Geometry> geomObject = *stadiumGeomsIter;
    assert(geomObject != boost::intrusive_ptr<Object>());
    boost::intrusive_ptr<Resource<GeometryData>> adboardGeom = geomObject->GetGeometryData();

    adboardGeom->resourceMutex.lock();

    std::vector<MaterializedTriangleMesh>& tmesh =
        adboardGeom->GetResource()->GetTriangleMeshesRef();

    for (unsigned int i = 0; i < tmesh.size(); i++) {
      if (tmesh.at(i).material.diffuseTexture != boost::intrusive_ptr<Resource<Surface>>()) {
        std::string identString = tmesh.at(i).material.diffuseTexture->GetIdentString();
        // printf("%s\n", identString.c_str());
        if (identString.find("ad_placeholder") == 0) {
          tmesh.at(i).material.diffuseTexture =
              adboardSurfaces.at(nextAdboard++ % adboardSurfaces.size());
          tmesh.at(i).material.specular_amount = 0.2f;
          tmesh.at(i).material.shininess = 0.1f;
        }
      } else if (Verbose())
        printf("no diffuse texture\n");
    }

    adboardGeom->resourceMutex.unlock();

    geomObject->OnUpdateGeometryData();

    stadiumGeomsIter++;
  }
}

void Match::UpdateControllerSetup() {
  // remove current gamers
  teams[0]->DeleteHumanGamers();
  teams[1]->DeleteHumanGamers();

  if (online::OnlineSession::GetInstance().IsInOnlineMatch()) {
    const bool isHost = online::OnlineSession::GetInstance().IsHost();
    const std::vector<SideSelection> sides = menuTask->GetControllerSetup();
    bool hasLocalHome = false;
    bool hasLocalAway = false;
    for (unsigned int i = 0; i < sides.size(); ++i) {
      const int cid = sides.at(i).controllerID;
      if ((sides.at(i).side == -1 || sides.at(i).side == 1) && cid >= 0 &&
          cid < static_cast<int>(controllers.size()) && controllers.at(cid)) {
        const int teamIdx = (sides.at(i).side == -1) ? 0 : 1;
        if (teamIdx == 0)
          hasLocalHome = true;
        else
          hasLocalAway = true;
        teams[teamIdx]->AddHumanGamer(controllers.at(cid), (e_PlayerColor)i);
      }
    }
    if (!hasLocalHome && !hasLocalAway) {
      const int fallbackTeam = (online::OnlineSession::GetInstance().GetLocalSideSelection() == 1)
                                   ? 1
                                   : ((online::OnlineSession::GetInstance().GetLocalSideSelection() == -1)
                                          ? 0
                                          : (isHost ? 0 : 1));
      if (!controllers.empty() && controllers.at(0) &&
          !online::OnlineSession::GetInstance().IsSpectator()) {
        teams[fallbackTeam]->AddHumanGamer(controllers.at(0), (e_PlayerColor)0);
        if (fallbackTeam == 0)
          hasLocalHome = true;
        else
          hasLocalAway = true;
      }
    }
    int remoteTeam = -1;
    const int remoteChosen = online::OnlineSession::GetInstance().GetRemoteSideSelection();
    if (remoteChosen == -1) {
      remoteTeam = 0;
    } else if (remoteChosen == 1) {
      remoteTeam = 1;
    } else if (!online::OnlineSession::GetInstance().HasRemoteSideSync()) {
      remoteTeam = (hasLocalHome && !hasLocalAway)
                       ? 1
                       : ((hasLocalAway && !hasLocalHome) ? 0 : (isHost ? 1 : 0));
    }
    if (remoteTeam >= 0) {
      if (IHIDevice* remote = online::OnlineSession::GetInstance().GetRemoteController()) {
        teams[remoteTeam]->AddHumanGamer(remote, (e_PlayerColor)1);
      }
    }
    return;
  }

  // add new
  const std::vector<SideSelection> sides = menuTask->GetControllerSetup();
  for (unsigned int i = 0; i < sides.size(); i++) {
    const int controllerID = sides.at(i).controllerID;
    if ((sides.at(i).side == -1 || sides.at(i).side == 1) && controllerID >= 0 &&
        controllerID < static_cast<int>(controllers.size())) {
      int teamID = int(round(sides.at(i).side * 0.5 + 0.5));
      teams[teamID]->AddHumanGamer(controllers.at(controllerID),
                                   (e_PlayerColor)i);  // todo: proper color
      // printf("team id %i, %i\n", teamID, sides.at(i).controllerID);
    }
  }
}

void Match::SetHUDVisible(bool visible) {
  if (radar) {
    const bool showRadar = visible && (GetConfiguration()->GetInt("hud_radar_mode", 0) != 2);
    showRadar ? radar->Show() : radar->Hide();
  }
  if (scoreboard) {
    const bool showBoard = visible && GetConfiguration()->GetBool("hud_scoreboard", true);
    showBoard ? scoreboard->Show() : scoreboard->Hide();
  }
  if (playerHUD)
    visible ? playerHUD->Show() : playerHUD->Hide();
  if (academyHUD)
    visible ? academyHUD->Show() : academyHUD->Hide();
  // A message up when an overlay opens would otherwise stay behind it: it
  // only expires while the match runs.
  if (!visible && messageCaption)
    messageCaption->Hide();
}

void Match::RumblePlayingPads(float lowFrequency, float highFrequency, unsigned int duration_ms) {
  for (int t = 0; t < 2; t++) {
    for (HumanGamer* gamer : teams[t]->GetHumanGamers()) {
      IHIDevice* device = gamer ? gamer->GetHIDevice() : nullptr;
      if (device && device->GetDeviceType() == e_HIDeviceType_Gamepad)
        device->SetRumble(lowFrequency, highFrequency, duration_ms);
    }
  }
}

void Match::SpamMessage(const std::string& msg, int time_ms) {
  std::lock_guard<std::mutex> lock(hudRequestMutex);
  pendingMessage = msg;
  pendingMessageTime_ms = time_ms;
  hasPendingMessage = true;
}

Player* Match::GetPlayer(int playerID) {
  for (int t = 0; t < 2; t++) {
    for (unsigned int p = 0; p < teams[t]->GetAllPlayers().size(); p++) {
      if (teams[t]->GetAllPlayers().at(p)->GetID() == playerID) {
        return teams[t]->GetAllPlayers().at(p).get();
      }
    }
  }

  assert(1 == 2);  // shouldn't be here ;)
  return 0;
}

void Match::GetAllTeamPlayers(int teamID, std::vector<Player*>& players) {
  teams[teamID]->GetAllPlayers(players);
}

void Match::GetActiveTeamPlayers(int teamID, std::vector<Player*>& players) {
  teams[teamID]->GetActivePlayers(players);
}

void Match::GetOfficialPlayers(std::vector<PlayerBase*>& players) {
  officials->GetPlayers(players);
}

const MentalImage* Match::GetMentalImage(int history_ms) {
  if (mentalImages.empty()) {
    auto mentalImage = std::make_shared<MentalImage>(this);
    mentalImage->TakeSnapshot();
    mentalImages.push_back(mentalImage);
  }
  int index = int(round((float)history_ms / 10.0));
  if (index >= (signed int)mentalImages.size())
    index = mentalImages.size() - 1;
  if (index < 0)
    index = 0;

  mentalImages.at(index)->SetTimeStampNeg_ms(index * 10.0f);

  return mentalImages.at(index).get();
}

void Match::UpdateLatestMentalImageBallPredictions() {
  if (mentalImages.size() > 0)
    mentalImages.at(0)->UpdateBallPredictions();
}

void Match::ResetSituation(const Vector3& focusPos) {
  camPos.clear();
  SetBallRetainer(nullptr);
  SetGoalScored(false);
  mentalImages.clear();
  goalScored = false;
  ballIsInGoal = false;
  for (unsigned int i = 0; i < e_TouchType_SIZE; i++) {
    lastTouchTeamIDs[i] = -1;
  }
  lastTouchTeamID = -1;
  lastGoalScorer = 0;
  bestPossessionTeamID = -1;

  mentalImages.clear();
  possessionSideHistory->Clear();

  lastBodyBallCollisionTime_ms = 0;
  recentShotActive = false;
  lastShotTriggerTime_ms = 0;
  ClearShotDrama();

  ball->ResetSituation(focusPos);
  teams[0]->ResetSituation(focusPos);
  teams[1]->ResetSituation(focusPos);

  // reset temporalsmoother vars
  // todo: not sure if we may access buf_ vars here
  /*
    buf_cameraOrientation.Clear();
    buf_cameraNodeOrientation.Clear();
    buf_cameraNodePosition.Clear();
    buf_cameraFOV.Clear();
  */
}

int Match::PeriodEndMinute() const {
  switch (matchPhase) {
    case e_MatchPhase_PreMatch:
    case e_MatchPhase_1stHalf:
      return 45;
    case e_MatchPhase_1stExtraTime:
      return 105;
    case e_MatchPhase_2ndExtraTime:
    case e_MatchPhase_Penalties:
      return 120;
    default:
      return 90;
  }
}

int Match::TotalCards() const {
  int cards = 0;
  for (int t = 0; t < 2; t++) {
    if (!teams[t])
      continue;
    for (const auto& player : teams[t]->GetAllPlayers())
      cards += player->GetCards();
  }
  return cards;
}

unsigned long Match::GetPeriodEndTime_ms() const {
  return static_cast<unsigned long>(PeriodEndMinute() + std::max(0, addedMinutes.load())) * 60000UL;
}

void Match::StartPenaltyShootout() {
  shootoutActive = true;
  shootoutKickResolved = false;
  shootoutTurnTeam = 0;
  shootoutScore[0] = 0;
  shootoutScore[1] = 0;
  shootoutKicks[0] = 0;
  shootoutKicks[1] = 0;
  if (matchData) {
    matchData->SetShootoutPlayed(true);
    matchData->SetShootoutScore(0, 0);
    matchData->SetShootoutScore(1, 0);
  }
  SpamMessage("PENALTY SHOOTOUT!", 3000);
  TriggerCommentary(CommentaryEvent::LateDrama);
  AddExcitementBoost(0.75f, 5000);
}

void Match::RecordPenaltyShootoutOutcome(bool scored) {
  if (!shootoutActive || shootoutKickResolved)
    return;
  shootoutKickResolved = true;
  const int t = std::clamp(shootoutTurnTeam, 0, 1);
  shootoutKicks[t]++;
  if (scored) {
    shootoutScore[t]++;
    if (matchData) {
      matchData->SetShootoutScore(t, shootoutScore[t]);
    }
    SpamMessage("PENALTY SCORED!  " + int_to_str(shootoutScore[0]) + " - " +
                    int_to_str(shootoutScore[1]),
                2200);
    TriggerCommentary(CommentaryEvent::Goal);
    AddExcitementBoost(0.85f, 3500);
  } else {
    SpamMessage("PENALTY MISSED!  " + int_to_str(shootoutScore[0]) + " - " +
                    int_to_str(shootoutScore[1]),
                2200);
    TriggerCommentary(CommentaryEvent::Save);
    AddExcitementBoost(0.65f, 2500);
  }
}

bool Match::ShouldEndShootout() const {
  if (!shootoutActive)
    return false;
  const int k0 = shootoutKicks[0];
  const int k1 = shootoutKicks[1];
  const int s0 = shootoutScore[0];
  const int s1 = shootoutScore[1];
  // Best of 5: check mathematical clinch
  if (k0 <= 5 && k1 <= 5) {
    const int rem0 = 5 - k0;
    const int rem1 = 5 - k1;
    if (s0 > s1 + rem1 || s1 > s0 + rem0) {
      return true;
    }
    if (k0 == 5 && k1 == 5 && s0 != s1) {
      return true;
    }
    return false;
  }
  // Sudden death: after equal kicks, any lead wins
  return (k0 == k1 && s0 != s1);
}

int Match::AdvanceShootoutTurn() {
  shootoutTurnTeam = 1 - shootoutTurnTeam;
  shootoutKickResolved = false;
  return shootoutTurnTeam;
}

void Match::SetMatchPhase(e_MatchPhase newMatchPhase) {
  matchPhase = newMatchPhase;
  periodGoals = 0;
  periodStartCards = TotalCards();
  addedMinutes = -1;
  if (matchPhase == e_MatchPhase_1stHalf)
    matchTime_ms = 0;
  else if (matchPhase == e_MatchPhase_2ndHalf)
    matchTime_ms = 2700000;
  else if (matchPhase == e_MatchPhase_1stExtraTime)
    matchTime_ms = 5400000;
  else if (matchPhase == e_MatchPhase_2ndExtraTime)
    matchTime_ms = 6300000;
  else if (matchPhase == e_MatchPhase_Penalties)
    matchTime_ms = 7200000;

  matchTimeExact_ms = static_cast<double>(matchTime_ms);

  if (matchPhase == e_MatchPhase_2ndHalf || matchPhase == e_MatchPhase_1stExtraTime) {
    teams[0]->RelaxFatigue(0.05f);
    teams[1]->RelaxFatigue(0.05f);
  }
  if (matchPhase == e_MatchPhase_1stHalf) {
    TriggerCommentary(CommentaryEvent::Kickoff);
  } else if (matchPhase == e_MatchPhase_2ndHalf) {
    TriggerCommentary(CommentaryEvent::SecondHalf);
  }
}

void Match::TriggerCommentary(CommentaryEvent event) {
#ifdef GF_ANDROID_LITE
  (void)event;
  return;
#endif
  Vector3 listenerPos(0, 0, 50);
  if (cameraNode)
    listenerPos = cameraNode->GetPosition();
  commentary.Trigger(event, actualTime_ms, listenerPos);
}

void Match::Pause(bool doPause) {
  if (doPause) {
    ClearShotDrama();
  }
  pause = doPause;
  if (auto gt = GetGameTask()) {
    gt->SetMatchLivePlaying(!doPause);
  }
  if (!doPause && !shotDramaSlowMoActive) {
    const int gameSpeed = clamp(GetConfiguration()->GetInt("match_game_speed", 0), -2, 2);
    if (Scheduler* sched = GetScheduler()) {
      sched->SetTaskSequenceTime("game", clamp(10 - gameSpeed, 8, 12));
    }
  }
}

void Match::ClearShotDrama() {
  shotDramaTimer_ms = 0;
  shotDramaDefendingTeamID = -1;
  shotDramaIsSavePhase = false;
  lastShotTriggerTime_ms = 0;
  if (shotDramaSlowMoActive) {
    shotDramaSlowMoActive = false;
    const int gameSpeed = clamp(GetConfiguration()->GetInt("match_game_speed", 0), -2, 2);
    if (Scheduler* sched = GetScheduler()) {
      sched->SetTaskSequenceTime("game", clamp(10 - gameSpeed, 8, 12));
    }
  }
}

void Match::TriggerShotDrama(int attackingTeamID, const Vector3& shotOrigin, float shotSpeed) {
  if (attackingTeamID < 0 || attackingTeamID > 1)
    return;

  if (IsGoalScored() || !IsInPlay() || shotSpeed < 15.0f)
    return;

  const int defendingID = 1 - attackingTeamID;
  const int defSide = teams[defendingID] ? teams[defendingID]->GetSide() : 1;
  const float goalX = pitchHalfW * static_cast<float>(defSide);
  const float dxToGoal = fabs(goalX - shotOrigin.coords[0]);
  if (dxToGoal > 16.5f || fabs(shotOrigin.coords[1]) > 20.16f)
    return;

  // Verify the ball is genuinely travelling toward the goalmouth, not a pass/backpass/clearance
  const Vector3 ballVel = ball ? ball->GetMovement() : Vector3(0);
  const float vxTowardGoal = ballVel.coords[0] * static_cast<float>(defSide);
  if (vxTowardGoal <= 11.0f)
    return;
  const float travelDt =
      static_cast<float>(std::fabs(goalX - shotOrigin.coords[0])) /
      std::max<float>(0.1f, static_cast<float>(std::fabs(ballVel.coords[0])));
  const float projectedY = shotOrigin.coords[1] + ballVel.coords[1] * travelDt;
  if (fabs(projectedY) > goalHalfWidth + 1.5f)
    return;

  recentShotActive = true;
  lastShotTime_ms = actualTime_ms;
  lastShotTriggerTime_ms = actualTime_ms;
  lastShotTeamID = attackingTeamID;

  shotDramaDuration_ms = 560;
  shotDramaTimer_ms = shotDramaDuration_ms;
  shotDramaDefendingTeamID = defendingID;
  shotDramaIsSavePhase = false;
  shotDramaFocusPos = Vector3(goalX, 0.0f, 1.35f);

  // Brief film-like slow motion ONLY right as a dangerous shot leaves the foot inside the penalty box
  if (!online::OnlineSession::GetInstance().IsInOnlineMatch()) {
    if (Scheduler* sched = GetScheduler()) {
      sched->SetTaskSequenceTime("game", 18);
    }
    shotDramaSlowMoActive = true;
  }
}

void Match::TriggerCameraShake(float intensity, int duration_ms) {
  if (intensity <= 0.0f || duration_ms <= 0)
    return;
  if (intensity >= cameraShakeIntensity || cameraShakeTimer_ms <= 0) {
    cameraShakeIntensity = clamp(intensity, 0.0f, 1.0f);
    cameraShakeDuration_ms = duration_ms;
    cameraShakeTimer_ms = duration_ms;
  }
}

void Match::TriggerImpactFreeze(int duration_ms) {
  if (duration_ms <= 0 || online::OnlineSession::GetInstance().IsInOnlineMatch())
    return;
  impactFreezeTimer_ms = std::max(impactFreezeTimer_ms, static_cast<int>(clamp(duration_ms, 10, 90)));
}

void Match::ExtendShotDramaForSave(int defendingTeamID, const Vector3& savePos, bool caught) {
  if (defendingTeamID < 0 || defendingTeamID > 1)
    return;
  if (IsGoalScored() || !IsInPlay() || !IsRecentShotThreat() || shotDramaTimer_ms <= 0) {
    return;
  }
  shotDramaDefendingTeamID = defendingTeamID;
  shotDramaIsSavePhase = true;
  shotDramaFocusPos = savePos;
  shotDramaDuration_ms = caught ? 240 : 320;
  shotDramaTimer_ms = shotDramaDuration_ms;

  TriggerCameraShake(caught ? 0.14f : 0.24f, caught ? 160 : 240);
  RumblePlayingPads(caught ? 0.22f : 0.36f, caught ? 0.32f : 0.58f, caught ? 120 : 180);

  // Keep brief save focus without bogging down gameplay pace
  if (!online::OnlineSession::GetInstance().IsInOnlineMatch()) {
    if (Scheduler* sched = GetScheduler()) {
      sched->SetTaskSequenceTime("game", 17);
    }
    shotDramaSlowMoActive = true;
  }
}

void Match::TriggerPlayerCommentary(Player* player, bool isGoal) {
#ifdef GF_ANDROID_LITE
  (void)player;
  (void)isGoal;
  return;
#endif
  if (!player || !player->GetPlayerData())
    return;
  Vector3 listenerPos(0, 0, 50);
  if (cameraNode)
    listenerPos = cameraNode->GetPosition();
  const int dbId = player->GetPlayerData()->GetDatabaseID();
  if (!commentary.TriggerPlayer(dbId, isGoal, actualTime_ms, listenerPos) && isGoal) {
    commentary.Trigger(CommentaryEvent::Goal, actualTime_ms, listenerPos);
  }
}

signed int Match::GetBestPossessionTeamID() {
  return bestPossessionTeamID;
}

void Match::GameOver() {
  TriggerCommentary(CommentaryEvent::FullTime);
  gameOver = true;
}

void Match::AddExcitementBoost(float amount, int duration_ms) {
  if (amount <= 0.0f || duration_ms <= 0)
    return;
  amount = clamp(amount, 0.0f, 1.0f);
  if (amount > excitementEventBoost)
    excitementEventBoost = amount;
  if (duration_ms > excitementEventTimer_ms)
    excitementEventTimer_ms = duration_ms;
}

void Match::UpdateCrowdAudio() {
  const Vector3 commPos = cameraNode ? cameraNode->GetPosition() : Vector3(0, 0, 50);
#ifdef __EMSCRIPTEN__
  if (actualTime_ms >= matchLazyPoll_ms + 400) {
    matchLazyPoll_ms = actualTime_ms;
    const unsigned long curGen = GetWebAudioReadyGeneration();
    if (curGen != matchLastWebAudioGen) {
      matchLastWebAudioGen = curGen;
      if (!lazyChantPaths.empty()) {
        for (int i = 0; i < 3; i++) {
          if (chantSounds[i])
            continue;
          const std::string& chantFile = lazyChantPaths[i % lazyChantPaths.size()];
          if (!std::filesystem::exists(chantFile))
            continue;
          auto chantRes = ResourceManagerPool::GetInstance()
                              .GetManager<SoundBuffer>(e_ResourceType_SoundBuffer)
                              ->Fetch(chantFile, true, true);
          chantSounds[i] = boost::static_pointer_cast<Sound>(
              ObjectFactory::GetInstance().CreateObject("chantsound" + int_to_str(i),
                                                        e_ObjectType_Sound));
          GetScene3D()->CreateSystemObjects(chantSounds[i]);
          chantSounds[i]->SetSoundBuffer(chantRes);
          chantSounds[i]->SetRadius(5000.0f);
          chantSounds[i]->SetGain(0.0f);
          chantSounds[i]->SetLoop(true);
          GetScene3D()->AddObject(chantSounds[i]);
        }
      }
      for (int t = 0; t < 2; t++) {
        if (goalMusic[t] || lazyGoalMusicPaths[t].empty() ||
            !std::filesystem::exists(lazyGoalMusicPaths[t]))
          continue;
        auto gRes = ResourceManagerPool::GetInstance()
                        .GetManager<SoundBuffer>(e_ResourceType_SoundBuffer)
                        ->Fetch(lazyGoalMusicPaths[t], true, true);
        goalMusic[t] = boost::static_pointer_cast<Sound>(
            ObjectFactory::GetInstance().CreateObject("goalmusic" + int_to_str(t),
                                                      e_ObjectType_Sound));
        GetScene3D()->CreateSystemObjects(goalMusic[t]);
        goalMusic[t]->SetSoundBuffer(gRes);
        goalMusic[t]->SetRadius(5000.0f);
        goalMusic[t]->SetGain(0.0f);
        goalMusic[t]->SetLoop(false);
        GetScene3D()->AddObject(goalMusic[t]);
      }
    }
  }
#endif
  if (!pause) {
    commentary.Process(actualTime_ms, commPos);
  }
  if (!pause) {
    float currentExcitement = 0.15f;
    if (IsGoalScored()) {
      currentExcitement = 1.0f;
    } else if (IsInPlay() && GetBestPossessionTeamID() != -1) {
      Team* possessionTeam = teams[GetBestPossessionTeamID()].get();
      Player* possessionPlayer = GetPlayer(possessionTeam->GetBestPossessionPlayerID());
      if (possessionPlayer) {
        float distance = (Vector3(pitchHalfW * -possessionTeam->GetSide(), 0, 0) -
                          possessionPlayer->GetPosition())
                             .GetLength();
        distance = clamp(distance / 80.0f, 0.3f, 0.7f);
        currentExcitement = pow(1.0f - distance, 1.2f);
      }
    }
    if (IsInPlay() && ball) {
      const Vector3 bpos = ball->Predict(0);
      const float boxDist = std::min((Vector3(-pitchHalfW, 0, 0) - bpos).Get2D().GetLength(),
                                     (Vector3(pitchHalfW, 0, 0) - bpos).Get2D().GetLength());
      if (boxDist < 22.0f) {
        const float boxDanger = (1.0f - boxDist / 22.0f) * 0.65f;
        const float speedBoost = clamp(ball->GetMovement().GetLength() / 32.0f, 0.0f, 0.35f);
        currentExcitement = std::max(currentExcitement, clamp(boxDanger + speedBoost, 0.0f, 1.0f));
      }
    }

    if (currentExcitement > excitement) {
      excitement = clamp(excitement * 0.97f + currentExcitement * 0.03f, 0.0f, 1.0f);
    } else {
      excitement = clamp(excitement * 0.997f + currentExcitement * 0.003f, 0.0f, 1.0f);
    }

    if (excitementEventTimer_ms > 0) {
      excitementEventTimer_ms = std::max(0, excitementEventTimer_ms - 10);
      excitementEventBoost *= excitementEventDecayRate;
      if (excitementEventTimer_ms == 0)
        excitementEventBoost = 0.0f;
    }
  }

  const float effectiveExcitement = clamp(excitement + excitementEventBoost, 0.0f, 1.0f);
  const float masterVolume = clamp(GetConfiguration()->GetReal("audio_volume", 0.5f), 0.0f, 1.0f);
  const bool crowdMuted = masterVolume == 0.0f;
  const float pauseFactor = pause ? 0.22f : 1.0f;
  const bool commSpeaking = commentary.IsSpeaking(actualTime_ms);
  const float crowdDuck = commSpeaking ? 0.42f : 1.0f;
  const float targetGain01 =
      (0.14f + effectiveExcitement * 0.30f) * masterVolume * pauseFactor * crowdDuck;
  const float targetGain02 =
      clamp((effectiveExcitement - 0.22f) / 0.78f, 0.0f, 1.0f) * 0.46f * masterVolume *
      pauseFactor * crowdDuck;

  if (crowdMuted) {
    crowdAmbientGain = 0.0f;
    crowdReactionGain = 0.0f;
  } else {
    const float ambientSmoothing =
        (targetGain01 > crowdAmbientGain) ? 0.12f : (commSpeaking ? 0.16f : 0.025f);
    const float reactionSmoothing =
        (targetGain02 > crowdReactionGain) ? 0.16f : (commSpeaking ? 0.16f : 0.035f);
    crowdAmbientGain += (targetGain01 - crowdAmbientGain) * ambientSmoothing;
    crowdReactionGain += (targetGain02 - crowdReactionGain) * reactionSmoothing;
  }

  if ((crowdMuted && crowd01->GetGain() != 0.0f) ||
      fabs(crowd01->GetGain() - crowdAmbientGain) >= crowdGainUpdateThreshold)
    crowd01->SetGain(crowdAmbientGain);
  if ((crowdMuted && crowd02->GetGain() != 0.0f) ||
      fabs(crowd02->GetGain() - crowdReactionGain) >= crowdGainUpdateThreshold)
    crowd02->SetGain(crowdReactionGain);

  const bool chantsEnabled = GetConfiguration()->GetBool("audio_chants_enabled", true);
  if (!pause && chantsEnabled && !crowdMuted && !IsGoalScored() &&
      matchPhase != e_MatchPhase_PreMatch) {
    if (!chantBurstActive) {
      if (actualTime_ms >= chantStateUntil_ms ||
          (effectiveExcitement > 0.78f && actualTime_ms + 7000 >= chantStateUntil_ms)) {
        for (int offset = 1; offset <= 3; offset++) {
          const int candidate = (activeChantIndex + offset + 3) % 3;
          if (chantSounds[candidate]) {
            activeChantIndex = candidate;
            chantBurstActive = true;
            chantStateUntil_ms = actualTime_ms + static_cast<unsigned long>(random(10000.0f, 14000.0f));
            chantSounds[candidate]->Poke(e_SystemType_Audio);
            break;
          }
        }
      }
    } else if (actualTime_ms >= chantStateUntil_ms) {
      chantBurstActive = false;
      chantStateUntil_ms = actualTime_ms + static_cast<unsigned long>(random(18000.0f, 28000.0f));
    }
  } else if (IsGoalScored() || !chantsEnabled || crowdMuted) {
    chantBurstActive = false;
    chantStateUntil_ms = std::max(chantStateUntil_ms, actualTime_ms + 14000);
  }

  const float speakDuck = commSpeaking ? 0.32f : 1.0f;
  const float targetChant =
      (!chantBurstActive || !chantsEnabled || crowdMuted || IsGoalScored() || pause ||
       matchPhase == e_MatchPhase_PreMatch)
          ? 0.0f
          : (0.26f + effectiveExcitement * 0.22f) * masterVolume * speakDuck;
  chantGain += (targetChant - chantGain) * 0.05f;
  if (targetChant == 0.0f && chantGain < 0.004f)
    chantGain = 0.0f;

  const Vector3 listenerPos = cameraNode ? cameraNode->GetPosition() : Vector3(0, 0, 50);
  for (int i = 0; i < 3; i++) {
    if (!chantSounds[i])
      continue;
    const float g = (i == activeChantIndex) ? chantGain : 0.0f;
    chantSounds[i]->SetPosition(listenerPos);
    if ((crowdMuted && chantSounds[i]->GetGain() != 0.0f) ||
        fabs(chantSounds[i]->GetGain() - g) >= crowdGainUpdateThreshold) {
      chantSounds[i]->SetGain(g);
    }
  }
  for (int t = 0; t < 2; t++) {
    if (!goalMusic[t])
      continue;
    float g = 0.0f;
    if (chantsEnabled && !crowdMuted && IsGoalScored() && lastGoalTeamID == t) {
      const float fadeOut = goalScoredTimer > 4800 ? clamp(1.0f - (goalScoredTimer - 4800) / 1400.0f, 0.0f, 1.0f) : 1.0f;
      const float goalMusicDuck = commSpeaking ? 0.55f : 1.0f;
      g = 0.58f * masterVolume * fadeOut * goalMusicDuck;
    }
    goalMusic[t]->SetPosition(listenerPos);
    if (fabs(goalMusic[t]->GetGain() - g) >= crowdGainUpdateThreshold)
      goalMusic[t]->SetGain(g);
  }
}

void Match::ToggleStatsOverlay() {
  std::lock_guard<std::mutex> lock(hudRequestMutex);
  pendingStatsToggle = !pendingStatsToggle;
}

void Match::GetCameraParams(float& zoom, float& height, float& fov, float& angleFactor) {
  zoom = cameraUserZoom;
  height = cameraUserHeight;
  fov = cameraUserFOV;
  angleFactor = cameraUserAngleFactor;
}

void Match::SetCameraParams(float zoom, float height, float fov, float angleFactor) {
  cameraUserZoom = zoom;
  cameraUserHeight = height;
  cameraUserFOV = fov;
  cameraUserAngleFactor = angleFactor;
}

void Match::SetCameraType(int type) {
  cameraType = clamp(type, 0, static_cast<int>(e_CameraType::Count) - 1);
  camPos.clear();
}

void Match::SetCameraFollow(int follow) {
  cameraFollow = clamp(follow, 0, 1);
  camPos.clear();
}

void Match::RefreshPausedCamera() {
  UpdateIngameCamera();
  fetchedbuf_cameraOrientation = cameraOrientation;
  fetchedbuf_cameraNodeOrientation = cameraNodeOrientation;
  fetchedbuf_cameraNodePosition = cameraNodePosition;
  fetchedbuf_cameraFOV = cameraFOV;
  fetchedbuf_cameraNearCap = cameraNearCap;
  fetchedbuf_cameraFarCap = cameraFarCap;
  if (camera) {
    camera->SetPosition(Vector3(0, 0, 0), false);
    camera->SetRotation(fetchedbuf_cameraOrientation, false);
    camera->SetFOV(fetchedbuf_cameraFOV);
    camera->SetCapping(fetchedbuf_cameraNearCap, fetchedbuf_cameraFarCap);
  }
  if (cameraNode) {
    cameraNode->SetPosition(fetchedbuf_cameraNodePosition, false);
    cameraNode->SetRotation(fetchedbuf_cameraNodeOrientation, false);
  }
}

void Match::UpdateIngameCamera() {
  // camera

  float fov = 0.5f + cameraUserFOV * 0.5f;
  float zoom = cameraUserZoom;
  float height = cameraUserHeight * 1.5f;

  Player* focusPlayer = GetDesignatedPossessionPlayer();
  if (cameraFollow == 1) {
    for (int t = 0; t < 2; ++t) {
      if (teams[t] && !teams[t]->GetHumanGamers().empty()) {
        HumanGamer* g = teams[t]->GetHumanGamers()[0];
        if (g && g->GetSelectedPlayerID() >= 0) {
          Player* p = teams[t]->GetPlayer(g->GetSelectedPlayerID());
          if (p && p->IsActive()) {
            focusPlayer = p;
            break;
          }
        }
      }
    }
  }

  float playerBias = (cameraFollow == 1) ? 0.85f : 0.6f;
  Vector3 focusPlayerPos = focusPlayer ? focusPlayer->GetPosition() : ball->Predict(0);
  Vector3 focusPlayerDir = focusPlayer ? focusPlayer->GetDirectionVec() : Vector3(1, 0, 0);
  Vector3 ballPos = ball->Predict(0) * (1.0f - playerBias) + focusPlayerPos * playerBias;
  ballPos += focusPlayerDir * 1.0f;
  if (teams[0] && teams[1]) {
    ballPos += Vector3(((teams[0]->GetFadingTeamPossessionAmount() - 1.0f) * -teams[0]->GetSide() +
                        (teams[1]->GetFadingTeamPossessionAmount() - 1.0f) * -teams[1]->GetSide()) *
                           4.0f,
                       0, 0);
  }
  ballPos.coords[2] *= 0.1f;

  float dramaW = 0.0f;
  Vector3 dramaFocusPt = ballPos;
  if (shotDramaTimer_ms > 0 && shotDramaDefendingTeamID >= 0 && shotDramaDefendingTeamID <= 1 &&
      (IsInPlay() || IsGoalScored())) {
    const int elapsed = std::max(0, shotDramaDuration_ms - shotDramaTimer_ms);
    const float rampIn = clamp(static_cast<float>(elapsed) / 55.0f, 0.0f, 1.0f);
    const float fadeOut = clamp(static_cast<float>(shotDramaTimer_ms) / 260.0f, 0.0f, 1.0f);
    dramaW = std::min(rampIn, fadeOut);
    const int defSide = teams[shotDramaDefendingTeamID] ? teams[shotDramaDefendingTeamID]->GetSide() : 1;
    const Vector3 goalCenter(pitchHalfW * static_cast<float>(defSide), 0.0f, 1.35f);
    Vector3 gkPos(pitchHalfW * static_cast<float>(defSide) - static_cast<float>(defSide) * 1.2f, 0.0f,
                  1.0f);
    if (teams[shotDramaDefendingTeamID]) {
      if (Player* gk = teams[shotDramaDefendingTeamID]->GetGoalie()) {
        if (gk->IsActive()) {
          gkPos = gk->GetPosition();
        }
      }
    }
    if (shotDramaIsSavePhase) {
      dramaFocusPt = gkPos * 0.45f + goalCenter * 0.35f + ballPos * 0.20f;
    } else {
      dramaFocusPt = goalCenter * 0.44f + gkPos * 0.32f + ballPos * 0.24f;
    }
    ballPos = ballPos * (1.0f - 0.68f * dramaW) + dramaFocusPt * (0.68f * dramaW);
  }

  float maxW = pitchHalfW * (0.84f + 0.13f * dramaW) * (1.0 / (zoom + 0.01f));
  float maxH = pitchHalfH * 0.60f * (1.0 / (zoom + 0.01f)) * (height * 0.75f + 0.25f);
  if (fabs(ballPos.coords[0]) > maxW)
    ballPos.coords[0] = maxW * signSide(ballPos.coords[0]);
  if (fabs(ballPos.coords[1]) > maxH)
    ballPos.coords[1] = maxH * signSide(ballPos.coords[1]);

  Vector3 shudder = Vector3(random(-0.1f, 0.1f), random(-0.1f, 0.1f), 0) *
                    (ball->GetMovement().GetLength() * 0.8f + 6.0f);
  shudder *= 0.2f;
  camPos.push_back(ballPos + shudder * ((float)camPos.size() / (float)camPosSize));
  if (camPos.size() > camPosSize)
    camPos.pop_front();

  Vector3 average;
  if (camPos.empty()) {
    average = ballPos;
  } else {
    float count = 0.0f;
    float indexSize = static_cast<float>(camPos.size());
    int index = 0;
    for (const auto& cp : camPos) {
      float weight = sin((index / indexSize - 0.3f) * 1.4f * pi) * 0.5f + 0.5f;
      weight *= pow(1.0f - index / indexSize, 0.3f);
      average += cp * weight;
      count += weight;
      index++;
    }
    average = (count > 1e-5f) ? (average / count) : ballPos;
  }
  if (dramaW > 0.001f) {
    const float avgPull = (shotDramaIsSavePhase ? 0.82f : 0.78f) * dramaW;
    average = average * (1.0f - avgPull) + dramaFocusPt * avgPull;
  }

  radian angleFac = 1.0f - cameraUserAngleFactor * 0.4f;
  const e_CameraType camMode = static_cast<e_CameraType>(
      clamp(cameraType, 0, static_cast<int>(e_CameraType::Count) - 1));
  if (auto prof = JsonModLoader::GetInstance().GetCameraProfile(static_cast<int>(camMode))) {
    zoom = clamp(zoom * prof->zoomMult, 0.1f, 3.0f);
    height = clamp(height + prof->heightOffset, -1.0f, 3.0f);
    fov = clamp(fov + prof->fovOffset, 0.1f, 2.0f);
    angleFac = clamp(angleFac * prof->angleScale, 0.1f, 2.0f);
  }
  if (dramaW > 0.001f) {
    // Center goal + goalkeeper + ball prominently inside frame with slight broadcast zoom-in
    fov = clamp(fov * (1.0f - 0.18f * dramaW), 0.1f, 2.0f);
  }

  if (!IsGoalScored() || (IsGoalScored() && goalScoredTimer < 1000)) {
    if (camMode == e_CameraType::Wide || camMode == e_CameraType::MidRange ||
        camMode == e_CameraType::Long || camMode == e_CameraType::PitchSide) {
      // Wide (0), Mid-Range (1), Long (2), Pitch Side (3)
      float distMult = 1.0f;
      float heightBias = 0.0f;
      float angleScale = 1.0f;
      float pitchTiltOffset = 0.0f;
      if (camMode == e_CameraType::MidRange) {
        distMult = 0.78f;
        heightBias = -1.6f;
        pitchTiltOffset = 0.02f;
      } else if (camMode == e_CameraType::Long) {
        distMult = 1.24f;
        heightBias = 3.2f;
        angleScale = 0.55f;
        pitchTiltOffset = -0.025f;
      } else if (camMode == e_CameraType::PitchSide) {
        distMult = 0.68f;
        heightBias = -4.2f;
        angleScale = 1.30f;
        pitchTiltOffset = 0.055f;
      }

      zoom = (0.6f + zoom * 1.0f) * (1.0f / fov) * distMult;
      height = std::max(2.2f, 4.0f + height * 10.0f + heightBias);
      float distRot = average.coords[1] / 800.0f;

      cameraOrientation.SetAngleAxis(
          clamp(distRot + (0.42f - height * 0.01f + pitchTiltOffset) * pi, 0.22f * pi, 0.48f * pi),
          Vector3(1, 0, 0));
      const float baseYaw =
          (-average.coords[0] / pitchHalfW) * (1.0f - angleFac) * angleScale * 0.25f * pi * 1.24f;
      cameraNodeOrientation.SetAngleAxis(baseYaw * (1.0f - 0.48f * dramaW), Vector3(0, 0, 1));
      const float baseCamX =
          average.coords[0] * (1.0f - cameraUserAngleFactor * 0.2f) * (1.0f - cameraUserZoom * 0.3f);
      const float centeredCamX = baseCamX * (1.0f - 0.80f * dramaW) + average.coords[0] * (0.80f * dramaW);
      cameraNodePosition =
          Vector3(centeredCamX, average.coords[1] * (0.9f - cameraUserZoom * 0.3f),
                  average.coords[2] * 0.2f) +
          Vector3(0, -41.4f - (cameraUserFOV * 3.7f) + pow(height, 1.2f) * 0.46f, 10.0f + height) *
              zoom;
      cameraFOV = clamp((fov * 28.0f) - (cameraNodePosition.coords[1] / 30.0f), 18.0f, 52.0f);
      cameraNearCap = std::max(5.0f, cameraNodePosition.coords[2] * 0.6f);
      cameraFarCap = 240.0f;

    } else if (camMode == e_CameraType::LiveBroadcast) {
      // TV Broadcast: gantry near midfield pan + zoom toward box action
      const Vector3 gantryPos(average.coords[0] * 0.32f, -48.0f - zoom * 8.0f,
                              16.0f + height * 6.0f);
      const Vector3 toTarget = (average - gantryPos);
      const float horizDist = std::max(1.0f, toTarget.Get2D().GetLength());
      const float yaw = std::atan2(toTarget.coords[0], -toTarget.coords[1]);
      const float tiltFromUp = std::atan2(horizDist, std::max(1.0f, gantryPos.coords[2]));
      cameraOrientation.SetAngleAxis(tiltFromUp, Vector3(1, 0, 0));
      cameraNodeOrientation.SetAngleAxis(-yaw, Vector3(0, 0, 1));
      cameraNodePosition = gantryPos;
      const float boxZoom = 1.0f - 0.18f * NormalizedClamp(fabs(average.coords[0]), 15.0f, pitchHalfW);
      cameraFOV = clamp((23.0f + (1.0f - zoom) * 7.0f) * boxZoom, 14.0f, 38.0f);
      cameraNearCap = 12.0f;
      cameraFarCap = 260.0f;

    } else if (camMode == e_CameraType::Blimp) {
      // Blimp: high overhead birds-eye view
      cameraOrientation = QUATERNION_IDENTITY;
      cameraNodeOrientation = QUATERNION_IDENTITY;
      cameraNodePosition = average * Vector3(0.95f, 0.85f, 0.0f) +
                           Vector3(0.0f, 0.0f, 64.0f + zoom * 24.0f);
      cameraFOV = 28.0f;
      cameraNearCap = 35.0f;
      cameraFarCap = 260.0f;

    } else if (IsInSetPiece() && GetReferee()->GetBuffer().desiredSetPiece == e_SetPiece_Corner) {
      // PES 2013 behind-the-taker corner kick camera looking into the penalty box
      Vector3 ballPos2D = ball->Predict(0).Get2D();
      Vector3 dir = focusPlayerDir.Get2D().GetNormalized(Vector3(0, 1, 0));
      const float yaw = std::atan2(dir.coords[0], dir.coords[1]);
      cameraOrientation.SetAngleAxis(0.43f * pi, Vector3(1, 0, 0));
      cameraNodeOrientation.SetAngleAxis(-yaw, Vector3(0, 0, 1));
      cameraNodePosition = ballPos2D - dir * 5.2f + Vector3(0.0f, 0.0f, 2.3f);
      cameraFOV = 36.0f;
      cameraNearCap = 1.0f;
      cameraFarCap = 220.0f;

    } else if (camMode == e_CameraType::Player) {
      // Player follow behind controlled player looking toward opponent goal
      Vector3 dir = focusPlayerDir.Get2D().GetNormalized(Vector3(1, 0, 0));
      const int teamSide = focusPlayer && focusPlayer->GetTeam() ? focusPlayer->GetTeam()->GetSide() : -1;
      const Vector3 toOppGoal = (Vector3(-teamSide * pitchHalfW, 0.0f, 0.0f) - focusPlayerPos)
                                    .Get2D()
                                    .GetNormalized(dir);
      dir = (dir * 0.4f + toOppGoal * 0.6f).GetNormalized(toOppGoal);
      const float yaw = std::atan2(dir.coords[0], dir.coords[1]);
      const float backDist = 8.5f + (1.0f - zoom) * 5.0f;
      const float camZ = 3.0f + height * 2.2f;
      cameraOrientation.SetAngleAxis(0.39f * pi, Vector3(1, 0, 0));
      cameraNodeOrientation.SetAngleAxis(-yaw, Vector3(0, 0, 1));
      cameraNodePosition = focusPlayerPos - dir * backDist + Vector3(0.0f, 0.0f, camZ);
      cameraFOV = 34.0f + fov * 10.0f;
      cameraNearCap = 2.0f;
      cameraFarCap = 220.0f;

    } else {
      // Vertical (7): rotated 90 degrees so goals face bottom -> top
      const float camZ = 22.0f + height * 9.0f;
      const float backX = 36.0f + (1.0f - zoom) * 14.0f;
      cameraOrientation.SetAngleAxis(0.34f * pi, Vector3(1, 0, 0));
      cameraNodeOrientation.SetAngleAxis(-0.5f * pi, Vector3(0, 0, 1));
      cameraNodePosition =
          Vector3(clamp(average.coords[0] - backX, -pitchHalfW - 42.0f, pitchHalfW - 6.0f),
                  average.coords[1] * 0.85f, camZ);
      cameraFOV = clamp(28.0f + fov * 6.0f, 20.0f, 44.0f);
      cameraNearCap = 12.0f;
      cameraFarCap = 240.0f;
    }

    if (dramaW > 0.001f) {
      cameraFOV = clamp(cameraFOV - 6.5f * dramaW, 14.0f, 52.0f);
    }

    if (cameraShakeTimer_ms > 0 && cameraShakeDuration_ms > 0) {
      const float env = static_cast<float>(cameraShakeTimer_ms) /
                        static_cast<float>(cameraShakeDuration_ms);
      const float amp = cameraShakeIntensity * env * env;
      const float t = static_cast<float>(actualTime_ms) * 0.065f;
      cameraNodePosition.coords[0] += std::sin(t * 1.9f) * amp * 0.55f;
      cameraNodePosition.coords[1] += std::cos(t * 2.3f) * amp * 0.42f;
      cameraNodePosition.coords[2] += std::sin(t * 3.1f) * amp * 0.28f;
    }

  } else {
    // 2-angle broadcast goal celebration cam (Angle 1: hero close-up, Angle 2: stadium sweep)
    Vector3 targetPos = ball->Predict(0).Get2D();
    if (lastGoalScorer) {
      targetPos = lastGoalScorer->GetPosition();
    }

    if (goalScoredTimer < 2600) {
      const radian rot = static_cast<float>(goalScoredTimer) * 0.00055f;
      cameraOrientation.SetAngleAxis(0.46f * pi, Vector3(1, 0, 0));
      cameraNodeOrientation.SetAngleAxis(rot, Vector3(0, 0, 1));
      cameraNodePosition =
          targetPos + Vector3(0, -1, 0).GetRotated2D(rot) * 11.5f + Vector3(0, 0, 2.3f);
      cameraFOV = 31.0f;
    } else {
      const radian rot = 1.43f + static_cast<float>(goalScoredTimer - 2600) * 0.00032f;
      cameraOrientation.SetAngleAxis(0.39f * pi, Vector3(1, 0, 0));
      cameraNodeOrientation.SetAngleAxis(rot, Vector3(0, 0, 1));
      cameraNodePosition =
          targetPos + Vector3(0, -1, 0).GetRotated2D(rot) * 23.0f + Vector3(0, 0, 8.8f);
      cameraFOV = 38.0f;
    }

    cameraNearCap = 1;
    cameraFarCap = 220;

    if (goalScoredTimer == 6000) {
      pause = true;
      sig_OnExtendedReplayMoment(this);
    }
  }
}

// THE SPICE

void Match::Get() {}

void Match::Process() {
  unsigned long time_ms =
      EnvironmentManager::GetInstance().GetTime_ms() - gameSequenceInfo.startTime_ms;
  timeSincePreviousProcess_ms = time_ms - GetPreviousProcessTime_ms();
  previousProcessTime_ms = time_ms;

  // Debug lighting shortcut. F1 is also the default keyboard Select binding,
  // so release builds must not swallow it.
  if (!IsReleaseVersion() && UserEventManager::GetInstance().GetKeyboardState(SDLK_F1)) {
    SetRandomSunParams();
    UserEventManager::GetInstance().SetKeyboardState(SDLK_F1, false);
  }

  if (IsAcademyMode()) {
    const bool rNow = UserEventManager::GetInstance().GetKeyboardState(SDLK_R);
    if (rNow && !academyPrevResetKey) {
      ResetAcademyScenario();
    }
    academyPrevResetKey = rNow;

    const bool kNow = UserEventManager::GetInstance().GetKeyboardState(SDLK_K);
    if ((kNow && !academyPrevKeeperKey) || pendingAcademyGkToggle.exchange(false)) {
      ToggleAcademyGoalkeeper();
    }
    academyPrevKeeperKey = kNow;
  }

  // Tell the game page once; the full-time screen used to be re-created
  // every frame. Wait while no page listens (an overlay is up), so the end of
  // the match is never missed.
  if (gameOver && !gameOverSignalled && !sig_OnGameOver.empty()) {
    gameOverSignalled = true;
    sig_OnGameOver(this);
  }

  {
    auto& onlineSess = online::OnlineSession::GetInstance();
    if (onlineSess.IsInOnlineMatch()) {
      if (onlineSess.IsHost() != prevOnlineHost_) {
        prevOnlineHost_ = onlineSess.IsHost();
        UpdateControllerSetup();
        if (onlineSess.IsHost()) {
          BroadcastOnlineMatchSnapshot();
          SpamMessage(TR("online_host_migrated"), 5000);
        }
      }
      if (onlineSess.ConsumeRemoteSceneJustJoined()) {
        UpdateControllerSetup();
        if (onlineSess.IsHost()) {
          BroadcastOnlineMatchSnapshot();
        }
        SpamMessage(TR("online_peer_rejoined_ready"), 5000);
      }
      if (onlineWaitingKickoffSync_ && onlineSess.IsRemoteMatchSceneReady()) {
        onlineWaitingKickoffSync_ = false;
        bool snapPaused = false;
        if (!onlineSess.IsHost()) {
          online::OnlineMatchSnapshot initSnap;
          if (onlineSess.GetLatestMatchSnapshot(initSnap)) {
            snapPaused = (initSnap.flags & online::OnlineMatchSnapshot::kFlagPaused) != 0;
          }
        }
        if (!snapPaused) {
          Pause(false);
        }
        SpamMessage(TR("online_kickoff_ready"), 3000);
      }
      bool remotePaused = false;
      if (onlineSess.ConsumeRemotePauseCommand(remotePaused)) {
        if (remotePaused) {
          Pause(true);
        } else {
          onlineWaitingKickoffSync_ = false;
          Pause(false);
        }
      }
    }
  }

  if (impactFreezeTimer_ms > 0 && !pause) {
    impactFreezeTimer_ms = std::max(0, impactFreezeTimer_ms - 10);
    if (cameraShakeTimer_ms > 0) {
      cameraShakeTimer_ms = std::max(0, cameraShakeTimer_ms - 10);
      if (cameraShakeTimer_ms == 0)
        cameraShakeIntensity = 0.0f;
    }
    if (autoUpdateIngameCamera)
      UpdateIngameCamera();
    return;
  }

  if (!pause) {
    const bool isOnlineMatch = online::OnlineSession::GetInstance().IsInOnlineMatch();
    const bool isOnlineGuest = isOnlineMatch && !online::OnlineSession::GetInstance().IsHost();

    if (isOnlineGuest) {
      ApplyOnlineMatchSnapshot();
      auto mentalImage = std::make_shared<MentalImage>(this);
      mentalImage->TakeSnapshot();
      mentalImages.insert(mentalImages.begin(), mentalImage);
      if (mentalImages.size() > 30) {
        mentalImages.pop_back();
      }
      officials->Process();
    } else {
      if (IsInPlay()) {
        CheckBallCollisions();  // todo: should not read geoms during process
      }

      // HIJ IS EEN HONDELUUUL

      referee->Process();

      // ball

      previousBallPos = ball->Predict(0);
      ball->Process();

    // create mental images for the AI to use (must stay 10ms-spaced so GK/AI reaction times match)
    auto mentalImage = std::make_shared<MentalImage>(this);
    mentalImage->TakeSnapshot();
    mentalImages.insert(mentalImages.begin(), mentalImage);
    if (mentalImages.size() > 30) {
      mentalImages.pop_back();
    }

    // obvious

    teams[0]->UpdateSwitch();
    teams[1]->UpdateSwitch();
    teams[0]->Process();
    teams[1]->Process();
    officials->Process();

    teams[0]->UpdatePossessionStats();
    teams[1]->UpdatePossessionStats();
    CalculateBestPossessionTeamID();

    if (GetBallRetainer() == 0) {
      signed int bestTeamID = GetBestPossessionTeamID();
      if (bestTeamID != -1) {
        Player* candidate = teams[GetBestPossessionTeamID()]->GetDesignatedTeamPossessionPlayer();
        if (candidate != GetDesignatedPossessionPlayer()) {
          unsigned int designatedTime =
              GetDesignatedPossessionPlayer()->GetTimeNeededToGetToBall_ms();
          unsigned int candidateTime = candidate->GetTimeNeededToGetToBall_ms();
          float timeRating = (float)(candidateTime + 10) / (float)(designatedTime + 10);
          if (timeRating < 0.85f)
            designatedPossessionPlayer = candidate;
        }
      } else {
        // just stick with current team
        designatedPossessionPlayer = teams[GetDesignatedPossessionPlayer()->GetTeamID()]
                                         ->GetDesignatedTeamPossessionPlayer();
      }
    } else {
      designatedPossessionPlayer = GetBallRetainer();
    }

    // if (GetDebugMode() == e_DebugMode_Tactical)
    // GetLargeDebugCircle()->SetPosition(designatedPossessionPlayer->GetPosition());

    CheckHumanoidCollisions();  // todo: should not read geoms during process

    // time

    if (IsInPlay() && !IsInSetPiece()) {
      matchTimeExact_ms +=
          MatchDurationGameTimeFromRealMilliseconds(10.0, matchDurationMinutes, matchTimeScale);
      matchTime_ms = static_cast<unsigned long>(matchTimeExact_ms);

      // The fourth official's board goes up as the period reaches its end.
      const bool timedPeriod =
          matchPhase == e_MatchPhase_1stHalf || matchPhase == e_MatchPhase_2ndHalf ||
          matchPhase == e_MatchPhase_1stExtraTime || matchPhase == e_MatchPhase_2ndExtraTime;
      if (timedPeriod && addedMinutes < 0 &&
          matchTime_ms >= static_cast<unsigned long>(PeriodEndMinute()) * 60000UL) {
        const int added =
            StoppageMinutes(periodGoals, TotalCards() - periodStartCards, PeriodEndMinute());
        addedMinutes = added;
        SpamMessage(TRF("ingame_added_time", {std::to_string(added)}), 3000);
      }
    }
    actualTime_ms += 10;
    if (shotDramaTimer_ms > 0) {
      shotDramaTimer_ms = std::max(0, shotDramaTimer_ms - 10);
      if (!shotDramaIsSavePhase && ball && shotDramaDefendingTeamID >= 0 &&
          shotDramaDefendingTeamID <= 1 && teams[shotDramaDefendingTeamID]) {
        const int defSide = teams[shotDramaDefendingTeamID]->GetSide();
        const Vector3 bPos = ball->Predict(0);
        const Vector3 bVel = ball->GetMovement();
        const bool crossedGoalLine = (std::fabs(bPos.coords[0]) >= pitchHalfW - 0.1f);
        const bool ballSlowOrRebounded =
            (bVel.coords[0] * static_cast<float>(defSide) < -2.5f) || (bVel.GetLength() < 6.0f);
        if ((crossedGoalLine || ballSlowOrRebounded) && shotDramaTimer_ms > 200) {
          shotDramaTimer_ms = 200;
        }
      }
      if (shotDramaTimer_ms <= 160 && shotDramaSlowMoActive) {
        shotDramaSlowMoActive = false;
        const int gameSpeed = clamp(GetConfiguration()->GetInt("match_game_speed", 0), -2, 2);
        if (Scheduler* sched = GetScheduler()) {
          sched->SetTaskSequenceTime("game", clamp(10 - gameSpeed, 8, 12));
        }
      }
      if (!IsInPlay() || IsGoalScored()) {
        ClearShotDrama();
      }
    }
    if (shotDramaTimer_ms <= 0 && shotDramaSlowMoActive) {
      ClearShotDrama();
    }
    if (cameraShakeTimer_ms > 0) {
      cameraShakeTimer_ms = std::max(0, cameraShakeTimer_ms - 10);
      if (cameraShakeTimer_ms == 0) {
        cameraShakeIntensity = 0.0f;
      }
    }
    if (IsGoalScored())
      goalScoredTimer += 10;
    else
      goalScoredTimer = 0;

    if (recentShotActive && IsInPlay() && !IsGoalScored() &&
        (actualTime_ms - lastShotTime_ms < 2600)) {
      const Vector3 bNow = ball->Predict(0);
      if (fabs(bNow.coords[0]) >= pitchHalfW - 0.15f && fabs(bNow.coords[1]) < goalHalfWidth + 3.2f) {
        TriggerCommentary(CommentaryEvent::CloseMiss);
        recentShotActive = false;
      }
    } else if (recentShotActive && actualTime_ms >= lastShotTime_ms + 2800) {
      recentShotActive = false;
    }

    if (IsInPlay() && !IsInSetPiece() && designatedPossessionPlayer)
      GetMatchData()->AddPossessionTime_10ms(designatedPossessionPlayer->GetTeamID());

    // check for goals

    bool t1goal = CheckForGoal(teams[0]->GetSide());
    bool t2goal = CheckForGoal(teams[1]->GetSide());
    if (t1goal)
      ballIsInGoal = true;
    if (t2goal)
      ballIsInGoal = true;
    if (IsInPlay() && !IsGoalScored()) {
      if (t1goal) {
        if (!shootoutActive) {
          matchData->SetGoalCount(teams[1]->GetID(), matchData->GetGoalCount(1) + 1);
          teams[1]->GetController()->UpdateTactics();
        }
        goalScored = true;
        lastGoalTeamID = teams[1]->GetID();
      }
      if (t2goal) {
        if (!shootoutActive) {
          matchData->SetGoalCount(teams[0]->GetID(), matchData->GetGoalCount(0) + 1);
          teams[0]->GetController()->UpdateTactics();
        }
        goalScored = true;
        lastGoalTeamID = teams[0]->GetID();
      }
      if ((t1goal || t2goal) && shootoutActive) {
        RecordPenaltyShootoutOutcome(true);
      }
      if (t1goal || t2goal) {
        if (shotDramaTimer_ms > 450) {
          shotDramaTimer_ms = 450;
          shotDramaDuration_ms = 450;
        }
        recentShotActive = false;
        periodGoals++;
        const bool isLateGoal = (matchTime_ms >= 75UL * 60000UL);
        AddExcitementBoost(1.0f, isLateGoal ? 6500 : 5000);

        RumblePlayingPads(0.8f, 0.8f, 1000);
        TriggerCameraShake(0.32f, 380);

        // find out who scored
        bool ownGoal = true;
        if (GetLastTouchTeamID(e_TouchType_Intentional_Kicked) == GetLastGoalTeamID() ||
            GetLastTouchTeamID(e_TouchType_Intentional_Nonkicked) == GetLastGoalTeamID())
          ownGoal = false;

        if (ownGoal)
          TriggerCommentary(CommentaryEvent::OwnGoal);
        const float masterVol = clamp(GetConfiguration()->GetReal("audio_volume", 0.5f), 0.0f, 1.0f);
        if (GetConfiguration()->GetBool("audio_chants_enabled", true) && masterVol > 0.001f &&
            goalMusic[lastGoalTeamID]) {
          if (cameraNode)
            goalMusic[lastGoalTeamID]->SetPosition(cameraNode->GetPosition());
          goalMusic[lastGoalTeamID]->SetGain(0.65f * masterVol);
          goalMusic[lastGoalTeamID]->Poke(e_SystemType_Audio);
        }

        if (IsAcademyMode() && t2goal && academyResetCountdown_ms == 0) {
          academyGoals++;
          academyAttempts++;
          const float delta =
              academyRewardTracker.Update(ball->Predict(0), true, true, false, pitchHalfW);
          academyTotalReward += delta;
          academyResetCountdown_ms = 1600;
          inPlay = false;
          {
            std::lock_guard<std::mutex> lock(hudRequestMutex);
            hudAcademyGoals = academyGoals;
            hudAcademyAttempts = academyAttempts;
            hudAcademyReward = academyRewardTracker.GetEpisodeReward();
            hudAcademyProgress = academyRewardTracker.GetBestProgress();
          }
          char rBuf[32];
          std::snprintf(rBuf, sizeof(rBuf), "%+.2f", academyRewardTracker.GetEpisodeReward());
          SpamMessage(TRF("academy_goal_msg", {std::string(rBuf)}), 1600);
        } else if (IsAcademyMode() && t1goal && academyResetCountdown_ms == 0) {
          academyAttempts++;
          const float delta =
              academyRewardTracker.Update(ball->Predict(0), false, false, true, pitchHalfW);
          academyTotalReward += delta;
          academyResetCountdown_ms = 1200;
          inPlay = false;
          {
            std::lock_guard<std::mutex> lock(hudRequestMutex);
            hudAcademyGoals = academyGoals;
            hudAcademyAttempts = academyAttempts;
            hudAcademyReward = academyRewardTracker.GetEpisodeReward();
            hudAcademyProgress = academyRewardTracker.GetBestProgress();
          }
          SpamMessage(TR("academy_miss_msg"), 1200);
        }
        if (!IsAcademyMode()) {
          if (!ownGoal) {
            lastGoalScorer = teams[GetLastGoalTeamID()]->GetLastTouchPlayer();
            const int s0 = matchData->GetGoalCount(0);
            const int s1 = matchData->GetGoalCount(1);
            const int diff = std::abs(s0 - s1);
            const CommentaryEvent goalCtxEv =
                (s0 == s1) ? CommentaryEvent::EqualizerGoal
                           : ((diff >= 2) ? CommentaryEvent::DominantLead
                                          : CommentaryEvent::GoAheadGoal);
            if (lastGoalScorer) {
              if (!commentary.TriggerPlayer(lastGoalScorer->GetPlayerData()->GetDatabaseID(), true,
                                            actualTime_ms,
                                            cameraNode ? cameraNode->GetPosition()
                                                       : Vector3(0, 0, 50))) {
                TriggerCommentary(goalCtxEv);
              }
            } else {
              TriggerCommentary(goalCtxEv);
            }
            std::string goalWord = Localization::GetInstance().Translate("ingame_goal");
            if (lastGoalScorer && !shootoutActive) {
              const int scorerDbId = lastGoalScorer->GetPlayerData()->GetDatabaseID();
              matchData->AddGoalScorer(GetLastGoalTeamID(), scorerDbId,
                                       MatchMinuteText(GetMatchTime_ms(), PeriodEndMinute()));
              int playerGoals = 0;
              for (int gid : matchData->GetGoalScorers(GetLastGoalTeamID())) {
                if (gid == scorerDbId)
                  playerGoals++;
              }
              std::string badge;
              if (playerGoals >= 3) {
                badge = " [HAT-TRICK!]";
                TriggerCommentary(CommentaryEvent::LateDrama);
                AddExcitementBoost(0.95f, 7000);
              } else if (GetMatchTime_ms() >= 85UL * 60000UL && std::abs(s0 - s1) == 1) {
                badge = " [LATE WINNER!]";
                TriggerCommentary(CommentaryEvent::LateDrama);
                AddExcitementBoost(0.95f, 7000);
              }
              SpamMessage(goalWord + "! " + matchData->GetTeamData(GetLastGoalTeamID())->GetName() +
                              " (" + lastGoalScorer->GetPlayerData()->GetLastName() + ")" + badge,
                          4000);
            } else if (!shootoutActive) {
              SpamMessage(goalWord + "!", 4000);
            }
          } else {  // own goal
            lastGoalScorer = teams[abs(GetLastGoalTeamID() - 1)]->GetLastTouchPlayer();
            std::string ownGoalWord = Localization::GetInstance().Translate("ingame_owngoal");
            if (lastGoalScorer) {
              SpamMessage(ownGoalWord + "! " + lastGoalScorer->GetPlayerData()->GetLastName(), 4000);
            } else {
              SpamMessage(ownGoalWord + "!", 4000);
            }
          }
        }
      }
    }

    // Academy live checkpoint rewards, out-of-play & auto-reset loop
    if (IsAcademyMode()) {
      const Vector3 bPos = ball->Predict(0);
      if (academyResetCountdown_ms > 0) {
        academyResetCountdown_ms -= 10;
        if (academyResetCountdown_ms <= 0) {
          ResetAcademyScenario();
        }
      } else if (IsInPlay() && !IsGoalScored()) {
        const float delta = academyRewardTracker.Update(bPos, teams[0]->HasPossession(), false,
                                                        false, pitchHalfW);
        academyTotalReward += delta;
        {
          std::lock_guard<std::mutex> lock(hudRequestMutex);
          hudAcademyGoals = academyGoals;
          hudAcademyAttempts = academyAttempts;
          hudAcademyReward = academyRewardTracker.GetEpisodeReward();
          hudAcademyProgress = academyRewardTracker.GetBestProgress();
        }

        const bool outOfBounds =
            fabs(bPos.coords[0]) > pitchHalfW + 0.15f || fabs(bPos.coords[1]) > pitchHalfH + 0.15f;
        const bool awayGKCaught = (ballRetainer && ballRetainer->GetTeamID() == 1);
        if (academyScenario.endOnPossessionLoss && teams[1]->HasUniquePossession()) {
          academyOppPossession_ms += 10;
        } else {
          academyOppPossession_ms = 0;
        }
        const bool lostPossession =
            academyScenario.endOnPossessionLoss && academyOppPossession_ms >= 900;

        if (outOfBounds || awayGKCaught || lostPossession) {
          academyAttempts++;
          const float failDelta =
              academyRewardTracker.Update(bPos, false, false, true, pitchHalfW);
          academyTotalReward += failDelta;
          academyResetCountdown_ms = 1100;
          inPlay = false;
          {
            std::lock_guard<std::mutex> lock(hudRequestMutex);
            hudAcademyGoals = academyGoals;
            hudAcademyAttempts = academyAttempts;
            hudAcademyReward = academyRewardTracker.GetEpisodeReward();
            hudAcademyProgress = academyRewardTracker.GetBestProgress();
          }
          SpamMessage(TR(outOfBounds ? "academy_miss_msg" : "academy_lost_msg"), 1100);
        }
      }
    }

    // average possession side

    if (IsInPlay()) {
      const Vector3 bPos = ball->Predict(0);
      const Vector3 bVel = ball->GetMovement();
      if (GetBestPossessionTeamID() >= 0) {
        const int possId = GetBestPossessionTeamID();
        Team* possTeam = GetTeam(possId);
        if (possId != prevPossessionTeamID) {
          prevPossessionTeamID = possId;
          possessionChangeTime_ms = actualTime_ms;
          possessionChangeX = bPos.coords[0];
        }
        float sideValue = 0;
        sideValue += (GetTeam(0)->GetFadingTeamPossessionAmount() - 0.5f) * GetTeam(0)->GetSide();
        sideValue += (GetTeam(1)->GetFadingTeamPossessionAmount() - 0.5f) * GetTeam(1)->GetSide();
        possessionSideHistory->Insert(sideValue);

        if (possTeam && !IsInSetPiece() && !IsGoalScored() && !IsAcademyMode()) {
          const int oppSide = -possTeam->GetSide();
          const float advancedFromOwn = (bPos.coords[0] - possessionChangeX) * oppSide;
          const bool fromOwnHalf = (possessionChangeX * oppSide < -4.0f);
          if (fromOwnHalf && advancedFromOwn > 22.0f &&
              (actualTime_ms - possessionChangeTime_ms) <= 4500 &&
              bVel.coords[0] * oppSide > 2.5f) {
            TriggerCommentary(CommentaryEvent::CounterAttack);
          } else if (bPos.coords[0] * oppSide > (pitchHalfW - 18.5f) &&
                     fabs(bPos.coords[1]) < 21.0f && bVel.coords[0] * oppSide > 1.0f) {
            TriggerCommentary(CommentaryEvent::PenaltyBoxDanger);
          } else if (fabs(bPos.coords[0]) > pitchHalfW * 0.58f &&
                     (bPos.coords[0] * oppSide > 0.0f || bVel.coords[0] * oppSide > 2.0f)) {
            TriggerCommentary(CommentaryEvent::Attack);
          }
        }
      }
      if (!commentary.IsSpeaking(actualTime_ms) && (actualTime_ms % 12000) < 30) {
        const int minute = static_cast<int>(matchTime_ms / 60000UL);
        const int s0 = matchData ? matchData->GetGoalCount(0) : 0;
        const int s1 = matchData ? matchData->GetGoalCount(1) : 0;
        const int diff = std::abs(s0 - s1);
        if (minute >= 78 && diff <= 1) {
          TriggerCommentary(CommentaryEvent::LateDrama);
        } else if (diff >= 2 && random(0.0f, 1.0f) < 0.55f) {
          TriggerCommentary(CommentaryEvent::DominantLead);
        } else if (fabs(bPos.coords[0]) < pitchHalfW * 0.35f) {
          TriggerCommentary(CommentaryEvent::MidfieldBattle);
        } else {
          TriggerCommentary(CommentaryEvent::Ambient);
        }
      }
    }

    if (GetReferee()->GetBuffer().active == true &&
        (GetReferee()->GetCurrentFoulType() == 2 || GetReferee()->GetCurrentFoulType() == 3) &&
        GetReferee()->GetBuffer().stopTime < GetActualTime_ms() - 1000) {
      if (GetReferee()->GetBuffer().prepareTime > GetActualTime_ms()) {  // FOUL, film referee
        SetAutoUpdateIngameCamera(false);
        FollowCamera(cameraOrientation, cameraNodeOrientation, cameraNodePosition, cameraFOV,
                     officials->GetReferee()->GetPosition() + Vector3(0, 0, 0.8f), 1.5f);
        cameraNearCap = 1;
        cameraFarCap = 220;
        if (officials->GetReferee()->GetCurrentFunctionType() == e_FunctionType_Special)
          referee->AlterSetPiecePrepareTime(GetActualTime_ms() + 1000);
      } else {  // back to normal
        SetAutoUpdateIngameCamera(true);
      }
    }
    }  // end else (!isOnlineGuest)

    if (isOnlineMatch && !isOnlineGuest) {
      if (++onlineSnapCounter_ >= 3) {
        onlineSnapCounter_ = 0;
        BroadcastOnlineMatchSnapshot();
      }
    }

  } else {  // end if !pause
    auto& onlineSess = online::OnlineSession::GetInstance();
    const bool isOnlineMatch = onlineSess.IsInOnlineMatch();
    const bool isOnlineHost = isOnlineMatch && onlineSess.IsHost();
    if (GetIterations() <= 2) {
      onlinePausedBuffersDirty_ = true;
    }
    if (isOnlineHost) {
      if (++onlineSnapCounter_ >= 10) {
        onlineSnapCounter_ = 0;
        BroadcastOnlineMatchSnapshot();
      }
    } else if (isOnlineMatch) {
      ApplyOnlineMatchSnapshot();
      if (!onlineWaitingKickoffSync_) {
        online::OnlineMatchSnapshot latest;
        if (onlineSess.GetLatestMatchSnapshot(latest) &&
            (latest.flags & online::OnlineMatchSnapshot::kFlagPaused) == 0 &&
            (!onlineHasAppliedFirstSnap_ || latest.sequence != onlineLastAppliedSnapSeq_)) {
          Pause(false);
        }
      }
    }
  }

  UpdateCrowdAudio();

  if (autoUpdateIngameCamera)
    UpdateIngameCamera();

  if (!pause && !IsAcademyMode() && GetConfiguration()->GetBool("match_choreo_enabled", true)) {
    const unsigned int choreoDuration = 4500;
    if (actualTime_ms == 120 && matchData && matchData->GetTeamData(0)) {
      SpamMessage(TRF("match_choreo_banner", {matchData->GetTeamData(0)->GetName()}), 3800);
    }
    if (actualTime_ms <= choreoDuration + 100 && GetGraphicsSystem() &&
        GetGraphicsSystem()->GetRenderer3D()) {
      AtmosphereParams atmo = GetGraphicsSystem()->GetRenderer3D()->GetAtmosphereParams();
      const float pulse =
          (actualTime_ms < choreoDuration)
              ? clamp(1.0f - std::max(0.0f, (static_cast<float>(actualTime_ms) - 3400.0f) / 1100.0f),
                      0.0f, 1.0f)
              : 0.0f;
      if (fabs(atmo.choreoPulse - pulse) > 0.02f || (actualTime_ms >= choreoDuration && atmo.choreoPulse > 0.0f)) {
        atmo.choreoPulse = pulse;
        GetGraphicsSystem()->GetRenderer3D()->SetAtmosphereParams(atmo);
      }
    }
    if (actualTime_ms < choreoDuration) {
      // 4.5s Pre-Match Stadium Choreography sweep across packed stands -> center circle kickoff
      const float t = static_cast<float>(actualTime_ms) / static_cast<float>(choreoDuration);
      Vector3 standPos;
      if (t < 0.45f) {
        const float u = t / 0.45f;
        standPos = Vector3(-34.0f + u * 26.0f, -38.0f + u * 8.0f, 22.0f + sin(u * pi) * 6.0f);
      } else {
        const float u = (t - 0.45f) / 0.55f;
        const float smoothU = 0.5f - 0.5f * cos(u * pi);
        standPos = Vector3(-8.0f * (1.0f - smoothU), -30.0f * (1.0f - smoothU),
                           26.0f * (1.0f - smoothU) + 52.0f * smoothU);
      }

      Quaternion choreoOrient;
      Vector3 lookTarget = (t < 0.45f) ? Vector3(0.0f, 12.0f, 3.0f) : Vector3(0.0f, 0.0f, 0.0f);
      Vector3 lookDir = (lookTarget - standPos).GetNormalized(Vector3(0, 1, -0.4f));
      const float pitchAng = std::acos(clamp(-lookDir.coords[2], -1.0f, 1.0f));
      const float yawAng = std::atan2(lookDir.coords[1], lookDir.coords[0]) - 0.5f * pi;
      Quaternion qPitch, qYaw;
      qPitch.SetAngleAxis(pitchAng * 0.55f, Vector3(1, 0, 0));
      qYaw.SetAngleAxis(yawAng, Vector3(0, 0, 1));

      const float blendOut = clamp((t - 0.72f) / 0.28f, 0.0f, 1.0f);
      const float sBlend = blendOut * blendOut * (3.0f - 2.0f * blendOut);
      cameraOrientation = qPitch.GetSlerped(sBlend, cameraOrientation);
      cameraNodeOrientation = qYaw.GetSlerped(sBlend, cameraNodeOrientation);
      cameraNodePosition = standPos * (1.0f - sBlend) + cameraNodePosition * sBlend;
      cameraFOV = 44.0f * (1.0f - sBlend) + cameraFOV * sBlend;
      cameraNearCap = 2.0f * (1.0f - sBlend) + cameraNearCap * sBlend;
    }
  }  // end if !pause

  // tactics debug

  if (tacticsDebug && actualTime_ms % 1000 == 0) {
    for (unsigned int teamID = 0; teamID < 2; teamID++) {
      const TeamTactics& tactics = matchData->GetTeamData(teamID)->GetTactics();
      const map_Properties* userMods = tactics.userProperties.GetProperties();
      map_Properties::const_iterator tacIter = userMods->begin();
      int i = 0;
      while (tacIter != userMods->end()) {
        // printf("setting tactical debug item %s (%s)\n", (*tacIter).first.c_str(),
        // (*tacIter).second.c_str());
        float userValue = atof((*tacIter).second.c_str());
        float autoValue = 0.0f;  // autoTacticsModifiers.GetReal((*tacIter).first.c_str(), 0.5f);
        // float liveValue = liveTacticsModifiers.GetReal((*tacIter).first.c_str(), 0.5f);
        // printf("%s for team %i (entry %i): %f %f %f\n", (*tacIter).first.c_str(), teamID, i,
        // userValue, autoValue, liveValue);
        tacticsDebug->SetValue(i, 0, teamID, userValue);
        tacticsDebug->SetValue(i, 1, teamID, autoValue);
        // tacticsDebug->SetValue(i, 2, teamID, liveValue);
        tacIter++;
        i++;
      }
    }
  }

  // log

  if (!pause && _positionLogging) {
    std::string frame = "frame" + int_to_str(GetActualTime_ms() / 10) + ":\n";
    positionLogFile << frame.c_str();

    Vector3 pos = ball->Predict(0);
    std::string bla = "    ball: " + real_to_str(pos.coords[0]) + ", " +
                      real_to_str(pos.coords[1]) + ", " + real_to_str(pos.coords[2]) + "\n";
    positionLogFile << bla.c_str();

    std::vector<Player*> playas;
    int count = 1;
    for (int teamID = 0; teamID < 2; teamID++) {
      bla = "    team" + int_to_str(teamID + 1) + ":\n";
      positionLogFile << bla.c_str();
      GetActiveTeamPlayers(teamID, playas);
      for (unsigned int i = 0; i < playas.size(); i++) {
        Vector3 pos = playas.at(i)->GetPosition();
        bla = "        player" + int_to_str(count) + ": " + real_to_str(pos.coords[0]) + ", " +
              real_to_str(pos.coords[1]) + ", 0\n";
        positionLogFile << bla.c_str();
        count++;
      }
      playas.clear();
    }

    positionLogFile << bla.c_str();
  }

  iterations.Lock();
  iterations.data++;
  iterations.Unlock();
}

void Match::BroadcastOnlineMatchSnapshot() {
  online::OnlineMatchSnapshot snap{};
  if (inPlay)
    snap.flags |= online::OnlineMatchSnapshot::kFlagInPlay;
  if (inSetPiece)
    snap.flags |= online::OnlineMatchSnapshot::kFlagInSetPiece;
  if (goalScored)
    snap.flags |= online::OnlineMatchSnapshot::kFlagGoalScored;
  if (ballIsInGoal)
    snap.flags |= online::OnlineMatchSnapshot::kFlagBallInGoal;
  if (gameOver)
    snap.flags |= online::OnlineMatchSnapshot::kFlagGameOver;
  if (pause)
    snap.flags |= online::OnlineMatchSnapshot::kFlagPaused;

  snap.matchPhase = static_cast<uint8_t>(matchPhase);
  snap.matchTime_ms = static_cast<uint32_t>(matchTime_ms);
  snap.actualTime_ms = static_cast<uint32_t>(actualTime_ms);
  snap.scoreHome = static_cast<uint8_t>(clamp(matchData ? matchData->GetGoalCount(0) : 0, 0, 255));
  snap.scoreAway = static_cast<uint8_t>(clamp(matchData ? matchData->GetGoalCount(1) : 0, 0, 255));
  snap.team0Side = static_cast<int8_t>(teams[0] ? teams[0]->GetSide() : -1);
  snap.lastGoalTeamId = static_cast<int8_t>(lastGoalTeamID);

  const Vector3 bPos = ball->Predict(0);
  const Vector3 bVel = ball->GetMovement();
  snap.ballPos[0] = bPos.coords[0];
  snap.ballPos[1] = bPos.coords[1];
  snap.ballPos[2] = bPos.coords[2];
  snap.ballVel[0] = bVel.coords[0];
  snap.ballVel[1] = bVel.coords[1];
  snap.ballVel[2] = bVel.coords[2];

  std::vector<Player*> activePlayers[2];
  GetActiveTeamPlayers(0, activePlayers[0]);
  GetActiveTeamPlayers(1, activePlayers[1]);

  auto findPlayerSlot = [&](int teamIdx, const Player* target) -> int8_t {
    if (!target || teamIdx < 0 || teamIdx > 1)
      return -1;
    for (size_t i = 0; i < activePlayers[teamIdx].size(); ++i) {
      if (activePlayers[teamIdx][i] == target)
        return static_cast<int8_t>(i);
    }
    return -1;
  };

  for (int t = 0; t < 2; ++t) {
    int8_t ctrlSlot = -1;
    if (teams[t]) {
      const auto gamers = teams[t]->GetHumanGamers();
      if (!gamers.empty() && gamers[0] && gamers[0]->GetSelectedPlayer()) {
        ctrlSlot = findPlayerSlot(t, gamers[0]->GetSelectedPlayer());
      }
    }
    if (t == 0)
      snap.homeControlledSlot = ctrlSlot;
    else
      snap.awayControlledSlot = ctrlSlot;
  }

  if (ballRetainer) {
    for (int t = 0; t < 2; ++t) {
      const int8_t slot = findPlayerSlot(t, ballRetainer);
      if (slot >= 0) {
        snap.ballRetainerTeam = static_cast<int8_t>(t);
        snap.ballRetainerSlot = slot;
        break;
      }
    }
  }

  snap.playerCount = 0;
  for (int t = 0; t < 2; ++t) {
    for (size_t s = 0;
         s < activePlayers[t].size() && snap.playerCount < online::OnlineMatchSnapshot::kMaxPlayers;
         ++s) {
      int animId = -1;
      int frameNum = 0;
      Vector3 pos;
      radian ori = 0.0f;
      Vector3 vel;
      activePlayers[t][s]->GetOnlineSyncState(animId, frameNum, pos, ori, vel);

      online::OnlinePlayerSyncState& ps = snap.players[snap.playerCount++];
      ps.teamIdx = static_cast<uint8_t>(t);
      ps.slotIdx = static_cast<uint8_t>(s);
      ps.animId = static_cast<int16_t>(clamp(animId, -32767, 32767));
      ps.frameNum = static_cast<uint16_t>(clamp(frameNum, 0, 65535));
      ps.posX = pos.coords[0];
      ps.posY = pos.coords[1];
      ps.orientation = ori;
      ps.velX = vel.coords[0];
      ps.velY = vel.coords[1];
    }
  }

  online::OnlineSession::GetInstance().ReportLiveMatchProgress(
      static_cast<int>(snap.scoreHome), static_cast<int>(snap.scoreAway),
      static_cast<int64_t>(snap.matchTime_ms), static_cast<int>(snap.matchPhase), false);
  online::OnlineSession::GetInstance().SendMatchSnapshot(snap);
}

void Match::ApplyOnlineMatchSnapshot() {
  online::OnlineMatchSnapshot latest;
  if (!online::OnlineSession::GetInstance().GetLatestMatchSnapshot(latest)) {
    actualTime_ms += 10;
    return;
  }

  const bool isNewSnap =
      (!onlineHasAppliedFirstSnap_ || latest.sequence != onlineLastAppliedSnapSeq_);
  if (isNewSnap) {
    onlineCachedSnap_ = latest;
    onlineLastAppliedSnapSeq_ = latest.sequence;
    onlineHasAppliedFirstSnap_ = true;
    onlinePausedBuffersDirty_ = true;

    inPlay = (latest.flags & online::OnlineMatchSnapshot::kFlagInPlay) != 0;
    inSetPiece = (latest.flags & online::OnlineMatchSnapshot::kFlagInSetPiece) != 0;
    goalScored = (latest.flags & online::OnlineMatchSnapshot::kFlagGoalScored) != 0;
    ballIsInGoal = (latest.flags & online::OnlineMatchSnapshot::kFlagBallInGoal) != 0;
    gameOver = (latest.flags & online::OnlineMatchSnapshot::kFlagGameOver) != 0;
    matchPhase = static_cast<e_MatchPhase>(
        clamp(static_cast<int>(latest.matchPhase), 0, static_cast<int>(e_MatchPhase_Penalties)));
    matchTime_ms = latest.matchTime_ms;
    matchTimeExact_ms = static_cast<double>(latest.matchTime_ms);
    actualTime_ms = latest.actualTime_ms;
    lastGoalTeamID = latest.lastGoalTeamId;

    if (!onlineWaitingKickoffSync_ || (latest.flags & online::OnlineMatchSnapshot::kFlagPaused) == 0) {
      const bool snapPaused = (latest.flags & online::OnlineMatchSnapshot::kFlagPaused) != 0;
      if (!snapPaused) {
        onlineWaitingKickoffSync_ = false;
      }
      if (snapPaused != pause) {
        Pause(snapPaused);
      }
    }

    const int s0 = static_cast<int>(latest.scoreHome);
    const int s1 = static_cast<int>(latest.scoreAway);
    online::OnlineSession::GetInstance().ReportLiveMatchProgress(
        s0, s1, static_cast<int64_t>(latest.matchTime_ms), static_cast<int>(latest.matchPhase),
        false);
    for (int t = 0; t < 2; ++t) {
      const int newScore = (t == 0) ? s0 : s1;
      if (matchData) {
        matchData->SetGoalCount(t, newScore);
      }
      if (scoreboard) {
        scoreboard->SetGoalCount(t, newScore);
      }
      if (newScore > onlineLastSyncedScore_[t]) {
        AddExcitementBoost(1.0f, 5000);
        const int diff = std::abs(s0 - s1);
        const CommentaryEvent goalCtxEv =
            (s0 == s1) ? CommentaryEvent::EqualizerGoal
                       : ((diff >= 2) ? CommentaryEvent::DominantLead
                                      : CommentaryEvent::GoAheadGoal);
        TriggerCommentary(goalCtxEv);
        const float masterVol =
            clamp(GetConfiguration()->GetReal("audio_volume", 0.5f), 0.0f, 1.0f);
        if (GetConfiguration()->GetBool("audio_chants_enabled", true) && masterVol > 0.001f &&
            goalMusic[t]) {
          if (cameraNode)
            goalMusic[t]->SetPosition(cameraNode->GetPosition());
          goalMusic[t]->SetGain(0.65f * masterVol);
          goalMusic[t]->Poke(e_SystemType_Audio);
        }
        const std::string goalWord = Localization::GetInstance().Translate("ingame_goal");
        if (matchData && matchData->GetTeamData(t)) {
          SpamMessage(goalWord + "! " + matchData->GetTeamData(t)->GetName(), 4000);
        } else {
          SpamMessage(goalWord + "!", 4000);
        }
      }
      onlineLastSyncedScore_[t] = newScore;
    }
  } else {
    actualTime_ms += 10;
  }

  previousBallPos = ball->Predict(0);
  ball->ApplyOnlineState(
      Vector3(onlineCachedSnap_.ballPos[0], onlineCachedSnap_.ballPos[1],
              onlineCachedSnap_.ballPos[2]),
      Vector3(onlineCachedSnap_.ballVel[0], onlineCachedSnap_.ballVel[1],
              onlineCachedSnap_.ballVel[2]),
      isNewSnap);

  std::vector<Player*> activePlayers[2];
  GetActiveTeamPlayers(0, activePlayers[0]);
  GetActiveTeamPlayers(1, activePlayers[1]);

  const uint8_t count =
      std::min<uint8_t>(onlineCachedSnap_.playerCount, online::OnlineMatchSnapshot::kMaxPlayers);
  for (uint8_t i = 0; i < count; ++i) {
    const auto& ps = onlineCachedSnap_.players[i];
    if (ps.teamIdx < 2 && ps.slotIdx < activePlayers[ps.teamIdx].size()) {
      activePlayers[ps.teamIdx][ps.slotIdx]->ApplyOnlineState(
          ps.animId, ps.frameNum, Vector3(ps.posX, ps.posY, 0.0f), ps.orientation,
          Vector3(ps.velX, ps.velY, 0.0f), isNewSnap);
    }
  }

  if (onlineCachedSnap_.ballRetainerTeam >= 0 && onlineCachedSnap_.ballRetainerTeam < 2 &&
      onlineCachedSnap_.ballRetainerSlot >= 0 &&
      static_cast<size_t>(onlineCachedSnap_.ballRetainerSlot) <
          activePlayers[onlineCachedSnap_.ballRetainerTeam].size()) {
    ballRetainer = activePlayers[onlineCachedSnap_.ballRetainerTeam][onlineCachedSnap_.ballRetainerSlot];
  } else {
    ballRetainer = nullptr;
  }

  if (ballRetainer) {
    designatedPossessionPlayer = ballRetainer;
  } else {
    const Vector3 curBallPos = ball->Predict(0).Get2D();
    float bestDist2 = 1e9f;
    Player* nearest = nullptr;
    for (int t = 0; t < 2; ++t) {
      for (Player* p : activePlayers[t]) {
        const float d2 = (p->GetPosition().Get2D() - curBallPos).GetSquaredLength();
        if (d2 < bestDist2) {
          bestDist2 = d2;
          nearest = p;
        }
      }
    }
    if (nearest) {
      designatedPossessionPlayer = nearest;
    }
  }
  bestPossessionTeamID =
      designatedPossessionPlayer ? designatedPossessionPlayer->GetTeamID() : -1;

  if (isNewSnap) {
    for (int t = 0; t < 2; ++t) {
      const int ctrlSlot =
          (t == 0) ? onlineCachedSnap_.homeControlledSlot : onlineCachedSnap_.awayControlledSlot;
      if (ctrlSlot >= 0 && static_cast<size_t>(ctrlSlot) < activePlayers[t].size() && teams[t]) {
        const int targetPlayerId = activePlayers[t][ctrlSlot]->GetID();
        for (HumanGamer* hg : teams[t]->GetHumanGamers()) {
          if (hg) {
            hg->SetSelectedPlayerID(targetPlayerId);
          }
        }
      }
    }
  }

  if (IsGoalScored())
    goalScoredTimer += 10;
  else
    goalScoredTimer = 0;
}

void Match::PreparePutBuffers() {
  gameSequenceInfo = GetScheduler()->GetTaskSequenceInfo("game");
  unsigned long time_ms =
      EnvironmentManager::GetInstance().GetTime_ms() - gameSequenceInfo.startTime_ms;
  timeSincePreviousPreparePut_ms = time_ms - GetPreviousPreparePutTime_ms();
  previousPreparePutTime_ms = time_ms;

  // snapshot time is the time that is 'represented' by the snapshot
  unsigned long snapshotTime_ms = gameSequenceInfo.timesRan * gameSequenceInfo.sequenceTime_ms;
  // printf("%lu, %lu\n", (GetIterations() - 1) * 10, gameSequenceInfo.timesRan *
  // gameSequenceInfo.sequenceTime_ms); printf("PREP time: %lu, snapshot time: %lu, actual time:
  // %lu\n", time_ms, snapshotTime_ms, actualTime_ms);

  if (!GetPause() || onlinePausedBuffersDirty_) {
    if (onlinePausedBuffersDirty_) {
      onlinePausedFetchDirty_ = true;
      onlinePausedBuffersDirty_ = false;
    }
    ball->PreparePutBuffers(snapshotTime_ms);
    teams[0]->PreparePutBuffers(snapshotTime_ms);
    teams[1]->PreparePutBuffers(snapshotTime_ms);
    officials->PreparePutBuffers(snapshotTime_ms);
  }

  buf_cameraOrientation.SetValue(cameraOrientation, snapshotTime_ms);
  buf_cameraNodeOrientation.SetValue(cameraNodeOrientation, snapshotTime_ms);

  // test fun!
  // float xfun = sin((float)EnvironmentManager::GetInstance().GetTime_ms() * 0.001f) * 60;
  // float xfun = sin((float)(EnvironmentManager::GetInstance().GetTime_ms() +
  // PredictFrameTimeToGo_ms(7)) * 0.001f) * 60; float xfun = sin(snapshotTime_ms * 0.001f) * 60.0f;
  // buf_cameraNodePosition.SetValue(cameraNodePosition + Vector3(xfun, 0, 0), snapshotTime_ms);
  buf_cameraNodePosition.SetValue(cameraNodePosition, snapshotTime_ms);

  // printf("timetogo prediction: %i ms\n", PredictFrameTimeToGo_ms(7));

  buf_cameraFOV.SetValue(cameraFOV, snapshotTime_ms);
  buf_cameraNearCap = cameraNearCap;
  buf_cameraFarCap = cameraFarCap;

  buf_matchTime_ms = matchTime_ms;
  buf_actualTime_ms = actualTime_ms;
}

void Match::FetchPutBuffers() {
  if (GetIterations() < 1)
    return;  // no processes done yet

  unsigned long time_ms =
      EnvironmentManager::GetInstance().GetTime_ms() - gameSequenceInfo.startTime_ms;
  timeSincePreviousPut_ms = time_ms - GetPreviousPutTime_ms();
  previousPutTime_ms = time_ms;
  unsigned long putTime_ms =
      time_ms;  // - gameSequenceInfo.startTime_ms; // test: + PredictFrameTimeToGo_ms(7) - 15;
  // printf("FETCH time: %lu - seqstarttime: %lu = put time: %lu, times ran * 10: %i\n", time_ms,
  // gameSequenceInfo.startTime_ms, putTime_ms, (int)gameSequenceInfo.timesRan *
  // gameSequenceInfo.sequenceTime_ms); printf("FETCH buf - snapshot time delta: %i\n",
  // (int)putTime_ms - (int)gameSequenceInfo.timesRan * gameSequenceInfo.sequenceTime_ms);
  fetchedbuf_timeDelta =
      (int)putTime_ms - (int)gameSequenceInfo.timesRan * gameSequenceInfo.sequenceTime_ms;

  fetchedbuf_matchTime_ms = buf_matchTime_ms;
  fetchedbuf_actualTime_ms = buf_actualTime_ms;

  fetchedbuf_cameraOrientation = buf_cameraOrientation.GetValue(putTime_ms);
  fetchedbuf_cameraNodeOrientation = buf_cameraNodeOrientation.GetValue(putTime_ms);
  fetchedbuf_cameraNodePosition = buf_cameraNodePosition.GetValue(putTime_ms);
  fetchedbuf_cameraFOV = buf_cameraFOV.GetValue(putTime_ms);
  fetchedbuf_cameraNearCap = buf_cameraNearCap;
  fetchedbuf_cameraFarCap = buf_cameraFarCap;

  if (!GetPause() || onlinePausedFetchDirty_) {
    if (onlinePausedFetchDirty_) {
      onlinePausedPutDirty_ = true;
      onlinePausedFetchDirty_ = false;
    }
    ball->FetchPutBuffers(putTime_ms);
    teams[0]->FetchPutBuffers(putTime_ms);
    teams[1]->FetchPutBuffers(putTime_ms);
    officials->FetchPutBuffers(putTime_ms);
  }
}

void Match::Put() {
  if (GetIterations() < 2)
    return;  // no processes done yet (todo: this is not the correct way to measure that :p)

  // fun!
  // sunNode->SetPosition(Vector3(sin(buf_actualTime_ms * 0.001) * 3000, cos(buf_actualTime_ms *
  // 0.001) * 3000, 1000.0));

  /*
    unsigned long time_ms = EnvironmentManager::GetInstance().GetTime_ms();
    timeSincePreviousPut_ms = time_ms - GetPreviousPutTime_ms();
    previousPutTime_ms = time_ms;
    unsigned long putTime_ms = time_ms - gameSequenceInfo.startTime_ms; // test: +
    PredictFrameTimeToGo_ms(7) - 15;
    //printf("PUT time: %lu - seqstarttime: %lu = put time: %lu, times ran * 10: %i\n", time_ms,
    gameSequenceInfo.startTime_ms, putTime_ms, (int)gameSequenceInfo.timesRan *
    gameSequenceInfo.sequenceTime_ms);
    //printf("PUT put - snapshot time delta: %i\n", (int)putTime_ms - (int)gameSequenceInfo.timesRan
    * gameSequenceInfo.sequenceTime_ms);
  */

  camera->SetPosition(Vector3(0, 0, 0), false);
  camera->SetRotation(fetchedbuf_cameraOrientation, false);
  cameraNode->SetPosition(fetchedbuf_cameraNodePosition, false);
  /*
    int targetTime = EnvironmentManager::GetInstance().GetTime_ms() - 10;
    float bias = NormalizedClamp(targetTime, buf_testTime[0], buf_testTime[1] + 1);
    //printf("%i (%i - %i)\n", targetTime, buf_testTime[0], buf_testTime[1]);

    unsigned long time_ms = EnvironmentManager::GetInstance().GetTime_ms();
    int diff = buf_testTime[1] - buf_testTime[0];
    printf("%i to %i (%i)\n", buf_testTime[0] - time_ms, buf_testTime[1] - time_ms, diff);

    //printf("%f\n", bias);
    Vector3 resultPos = buf_testPos[0] * (1.0f - bias) + buf_testPos[1] * bias;
    cameraNode->SetPosition(resultPos, false);
  */

  cameraNode->SetRotation(fetchedbuf_cameraNodeOrientation, false);
  camera->SetFOV(fetchedbuf_cameraFOV);
  camera->SetCapping(fetchedbuf_cameraNearCap, fetchedbuf_cameraFarCap);
#ifdef GF_ANDROID_LITE
  if (cameraNode) {
    cameraNode->RecursiveUpdateSpatialData(e_SpatialDataType_Both);
  }
#endif

  const bool renderPausedUpdate = GetPause() && onlinePausedPutDirty_;
  if (renderPausedUpdate) {
    onlinePausedPutDirty_ = false;
  }

  if (!GetPause() || renderPausedUpdate) {
    if (GetDebugMode() == e_DebugMode_AI && GetDebugOverlay()) {
      int contextW, contextH, bpp;  // context
      GetScene2D()->GetContextSize(contextW, contextH, bpp);
      // fade out effect
      GetDebugOverlay()->SetAlpha(0.5f);
    }

    /*
        // side view hack
        Quaternion rot;
        rot.SetAngleAxis(pi * 0.5, Vector3(1, 0, 0));
        camera->SetPosition(Vector3(0, 0, 0), false);
        camera->SetRotation(rot, false);
        cameraNode->SetRotation(QUATERNION_IDENTITY, false);
        cameraNode->SetPosition(Vector3(0, -60, 1), false);
        camera->SetFOV(2);
    */

    ball->Put();
    teams[0]->Put();
    teams[1]->Put();
    officials->Put();

    if (GetGraphicsSystem() && GetGraphicsSystem()->GetRenderer3D()) {
      Renderer3D* r3d = GetGraphicsSystem()->GetRenderer3D();
      // Ground selection ring disabled: PES 2013 overhead floating name + bar replaces it.
      r3d->SetPlayerRings(0, false, Vector3(0), Vector3(0));
      r3d->SetPlayerRings(1, false, Vector3(0), Vector3(0));
    }

  } else {  // pause
    ProcessReplayMessages();
  }

  GetDynamicNode()->RecursiveUpdateSpatialData(e_SpatialDataType_Both);

  if (!pause || renderPausedUpdate) {
    teams[0]->Put2D();
    teams[1]->Put2D();

    // if (buf_actualTime_ms % 100 == 0) { // a better way would be to count iterations (this modulo
    // is irregular since not all process runs are put)
    //  clock

    int seconds = (int)(fetchedbuf_matchTime_ms / 1000.0) % 60;
    int minutes = (int)(fetchedbuf_matchTime_ms / 60000.0);

    std::string timeStr = "";
    if (minutes < 10)
      timeStr += "0";
    timeStr += int_to_str(minutes);
    timeStr += ":";
    if (seconds < 10)
      timeStr += "0";
    timeStr += int_to_str(seconds);
    const int added = addedMinutes;
    if (added > 0)
      timeStr += " +" + int_to_str(added);
    scoreboard->SetTimeStr(timeStr);
    //}
    scoreboard->SetGoalCount(0, matchData->GetGoalCount(0));
    scoreboard->SetGoalCount(1, matchData->GetGoalCount(1));
    if (teams[0] && teams[0]->GetController() && teams[1] && teams[1]->GetController()) {
      scoreboard->SetMentalityLevels(teams[0]->GetController()->GetMentalityLevel(),
                                     teams[1]->GetController()->GetMentalityLevel());
    }
    if (shootoutActive) {
      scoreboard->SetShootoutText("PEN  " + int_to_str(shootoutScore[0]) + " - " +
                                  int_to_str(shootoutScore[1]) + "  (" +
                                  int_to_str(shootoutKicks[0]) + "/" +
                                  int_to_str(shootoutKicks[1]) + ")");
    } else {
      scoreboard->SetShootoutText("");
    }

    bool toggleStats = false;
    {
      std::lock_guard<std::mutex> lock(hudRequestMutex);
      if (hasPendingMessage) {
        messageCaption->SetCaption(pendingMessage);
        const float w = messageCaption->GetTextWidthPercent();
        messageCaption->SetPosition(50.0f - w * 0.5f, 7.2f);
        messageCaption->Show();
        messageCaptionRemoveTime_ms = fetchedbuf_actualTime_ms + pendingMessageTime_ms;
        hasPendingMessage = false;
      }
      toggleStats = pendingStatsToggle;
      pendingStatsToggle = false;
    }
    if (toggleStats) {
      if (statsOverlay->IsVisible()) {
        statsOverlay->Hide();
      } else {
        statsOverlay->UpdateStats();
        statsOverlay->Show();
      }
    }

    if (statsOverlay->IsVisible())
      statsOverlay->UpdateStats();

    if (messageCaptionRemoveTime_ms <= fetchedbuf_actualTime_ms)
      messageCaption->Hide();

    // radar & player HUD

    radar->Put();
    if (playerHUD) {
      playerHUD->Put();
    }
    if (academyHUD && IsAcademyMode()) {
      int hudGoals = 0;
      int hudAttempts = 0;
      float hudReward = 0.0f;
      float hudProgress = 0.0f;
      {
        std::lock_guard<std::mutex> lock(hudRequestMutex);
        hudGoals = hudAcademyGoals;
        hudAttempts = hudAcademyAttempts;
        hudReward = hudAcademyReward;
        hudProgress = hudAcademyProgress;
      }
      academyHUD->UpdateTelemetry(TR(academyScenario.titleLocaleKey), hudGoals, hudAttempts,
                                  hudReward, hudProgress, academyWithKeeper.load());
    }

    if (tacticsDebug) {
      tacticsDebug->Redraw();
    }

    UpdateGoalNetting(GetBall()->BallTouchesNet());

    // replay
    CaptureReplayFrame(fetchedbuf_actualTime_ms + fetchedbuf_timeDelta);

    if (GetDebugMode() == e_DebugMode_AI && GetDebugOverlay())
      GetDebugOverlay()->OnChange();

  } else {
    teams[0]->Hide2D();
    teams[1]->Hide2D();
  }
}

boost::intrusive_ptr<Node> Match::GetDynamicNode() {
  return dynamicNode;
}

bool Match::IsWorldPosNearCamera(const Vector3& worldPos, float padMeters) const {
  if (!camera) {
    return true;
  }
  const Vector3 camPos = fetchedbuf_cameraNodePosition;
  const Quaternion camRot = fetchedbuf_cameraNodeOrientation * fetchedbuf_cameraOrientation;
  const float farCap = std::min(fetchedbuf_cameraFarCap, 115.0f);
  const float nearCap = fetchedbuf_cameraNearCap;
  const float fovRad = clamp(fetchedbuf_cameraFOV, 15.0f, 120.0f) * (pi / 180.0f);
  const float halfV = std::tan(fovRad * 0.5f) * 1.15f;
  const float halfH = halfV * 2.40f;

  struct FrustumCheckPlane {
    Vector3 origin;
    Vector3 normal;
  };
  const FrustumCheckPlane planes[6] = {
      {camPos + camRot * Vector3(0, 0, -nearCap), (camRot * Vector3(0, 0, -1)).GetNormalized()},
      {camPos + camRot * Vector3(0, 0, -farCap), (camRot * Vector3(0, 0, 1)).GetNormalized()},
      {camPos, (camRot * Vector3(-1.0f, 0.0f, -halfH)).GetNormalized()},
      {camPos, (camRot * Vector3(1.0f, 0.0f, -halfH)).GetNormalized()},
      {camPos, (camRot * Vector3(0.0f, -1.0f, -halfV)).GetNormalized()},
      {camPos, (camRot * Vector3(0.0f, 1.0f, -halfV)).GetNormalized()},
  };
  const Vector3 testPos = worldPos + Vector3(0.0f, 0.0f, 1.0f);
  for (int i = 0; i < 6; ++i) {
    const float dist = (testPos - planes[i].origin).GetDotProduct(planes[i].normal);
    if (dist < -padMeters) {
      return false;
    }
  }
  return true;
}

void Match::ApplyReplayFrame(unsigned long replayTime_ms) {
  for (unsigned int i = 0; i < replay.size(); i++) {
    /* todo: smoothing
    std::map<unsigned long, ReplayFrame>::iterator iter1 = replay.at(i).frames.find(first_ms);
    if (iter1 == replay.at(i).frames.end()) printf("FRAME NOT FOUND, SHOULD NOT HAPPEN AAARGHH\n");
    std::map<unsigned long, ReplayFrame>::iterator iter2 = replay.at(i).frames.find(last_ms);
    if (iter2 == replay.at(i).frames.end()) printf("FRAME NOT FOUND, SHOULD NOT HAPPEN AAARGHH\n");
    */

    blunted::circular_buffer<ReplaySpatialFrame>::iterator iter = replay.at(i)->frames.begin();
    while (iter != replay.at(i)->frames.end()) {
      if (iter->frameTime_ms >= replayTime_ms) {
        blunted::circular_buffer<ReplaySpatialFrame>::iterator iterPrev = iter;
        if (iterPrev != replay.at(i)->frames.begin())
          iterPrev--;
        const ReplaySpatialFrame& frame1 = *iterPrev;  //->frames.at(frame - 1);
        const ReplaySpatialFrame& frame2 = *iter;      //->frames.at(frame);
        int count = frame2.frameTime_ms - frame1.frameTime_ms;
        int offset = replayTime_ms - frame1.frameTime_ms;
        if (count == 0)
          count = 1;  // never divide by zero, will implode universe
        float bias = (float)offset / (float)count;
        // printf("bias: %f\n", bias);

        replay.at(i)->spatial->SetPosition(frame1.position * (1.0f - bias) + frame2.position * bias,
                                           false);
        // frame1.orientation.MakeSameNeighborhood(frame2.orientation); only needed for Lerp
        replay.at(i)->spatial->SetRotation(
            frame1.orientation.GetSlerped(bias, frame2.orientation).GetNormalized(), false);
        replay.at(i)->spatial->RecursiveUpdateSpatialData(e_SpatialDataType_Both);
        break;
      }
      iter++;
    }
  }

  std::vector<Player*> players;
  GetActiveTeamPlayers(0, players);
  GetActiveTeamPlayers(1, players);
  for (unsigned int i = 0; i < players.size(); i++) {
    players.at(i)->UpdateFullbodyNodes();
  }
  std::vector<PlayerBase*> playerOfficials;
  GetOfficialPlayers(playerOfficials);
  for (unsigned int i = 0; i < playerOfficials.size(); i++) {
    playerOfficials.at(i)->UpdateFullbodyNodes();
  }

  blunted::circular_buffer<ReplayBallTouchesNetFrame>::iterator iter =
      replayBallTouchesNetFrames.begin();
  while (iter != replayBallTouchesNetFrames.end()) {
    if (iter->frameTime_ms >= replayTime_ms) {
      bool ballTouchesNet = (*iter).ballTouchesNet;
      UpdateGoalNetting(ballTouchesNet);
      break;
    }
    iter++;
  }
}

void Match::GetReplaySpatials(std::list<boost::intrusive_ptr<Spatial>>& spatials) {
  spatials.push_back(teams[0]->GetSceneNode());
  teams[0]->GetSceneNode()->GetSpatials(spatials);
  spatials.push_back(teams[1]->GetSceneNode());
  teams[1]->GetSceneNode()->GetSpatials(spatials);
  spatials.push_back(ball->GetBallGeom());
  if (SuperDebug() || GetDebugMode() != e_DebugMode_Off) {
    spatials.push_back(GetGreenDebugPilon());
    spatials.push_back(GetBlueDebugPilon());
    spatials.push_back(GetYellowDebugPilon());
    spatials.push_back(GetRedDebugPilon());
    spatials.push_back(GetSmallDebugCircle1());
    spatials.push_back(GetSmallDebugCircle2());
    spatials.push_back(GetLargeDebugCircle());
  }
  spatials.push_back(officials->GetYellowCardGeom());
  spatials.push_back(officials->GetRedCardGeom());

  std::vector<Player*> players;
  GetActiveTeamPlayers(0, players);
  GetActiveTeamPlayers(1, players);
  for (unsigned int i = 0; i < players.size(); i++) {
    spatials.push_back(players.at(i)->GetHumanoidNode());
    players.at(i)->GetHumanoidNode()->GetSpatials(spatials);
  }
  std::vector<PlayerBase*> playerOfficials;
  GetOfficialPlayers(playerOfficials);
  for (unsigned int i = 0; i < playerOfficials.size(); i++) {
    spatials.push_back(playerOfficials.at(i)->GetHumanoidNode());
    playerOfficials.at(i)->GetHumanoidNode()->GetSpatials(spatials);
  }
}

void Match::CaptureReplayFrame(unsigned long replayTime_ms) {
#ifdef GF_ANDROID_LITE
  (void)replayTime_ms;
  return;
#endif
  for (unsigned int i = 0; i < replay.size(); i++) {
    Vector3 pos = replay.at(i)->spatial->GetPosition();
    Quaternion orient = replay.at(i)->spatial->GetRotation();

    ReplaySpatialFrame frame;
    frame.frameTime_ms = replayTime_ms;
    frame.position = pos;
    frame.orientation = orient;
    replay.at(i)->frames.push_back(frame);
  }

  ReplayBallTouchesNetFrame ballTouchesNetFrame;
  ballTouchesNetFrame.frameTime_ms = replayTime_ms;
  ballTouchesNetFrame.ballTouchesNet = GetBall()->BallTouchesNet();
  replayBallTouchesNetFrames.push_back(ballTouchesNetFrame);
}

bool Match::CheckForGoal(signed int side) {
  if (fabs(ball->Predict(10).coords[0]) < pitchHalfW - 1.0)
    return false;

  Line line;
  line.SetVertex(0, previousBallPos);
  line.SetVertex(1, ball->Predict(0));

  Triangle goal1;
  goal1.SetVertex(0, Vector3((pitchHalfW + lineHalfW + 0.11f) * side, 3.7f, 0));
  goal1.SetVertex(1, Vector3((pitchHalfW + lineHalfW + 0.11f) * side, -3.7f, 0));
  goal1.SetVertex(2, Vector3((pitchHalfW + lineHalfW + 0.11f) * side, 3.7f, 2.5f));
  goal1.SetNormals(Vector3(-side, 0, 0));
  Triangle goal2;
  goal2.SetVertex(0, Vector3((pitchHalfW + lineHalfW + 0.11f) * side, -3.7f, 0));
  goal2.SetVertex(1, Vector3((pitchHalfW + lineHalfW + 0.11f) * side, -3.7f, 2.5f));
  goal2.SetVertex(2, Vector3((pitchHalfW + lineHalfW + 0.11f) * side, 3.7f, 2.5f));
  goal2.SetNormals(Vector3(-side, 0, 0));

  // match->SetDebugPilon(Vector3(55 * side, 3.66, 2.44));
  // match->SetDebugPilon2(line.GetVertex(1));

  Vector3 intersectVec;
  bool intersect = goal1.IntersectsLine(line, intersectVec);
  if (!intersect) {
    intersect = goal2.IntersectsLine(line, intersectVec);
  }

  // extra check: ball could have gone 'in' via the side netting, if line begin == inside pitch, but
  // outside of post, and line end == in goal. disallow!
  if (fabs(previousBallPos.coords[1]) > 3.7 &&
      fabs(previousBallPos.coords[0]) > pitchHalfW - lineHalfW - 0.11)
    return false;

  if (intersect)
    return true;
  else
    return false;
}

void Match::CalculateBestPossessionTeamID() {
  if (GetBallRetainer() != 0) {
    int retainTeamID = GetBallRetainer()->GetTeamID();
    bestPossessionTeamID = retainTeamID;
  } else {
    int bestTime_ms[2] = {100000, 100000};
    for (int teamID = 0; teamID < 2; teamID++) {
      bestTime_ms[teamID] = teams[teamID]->GetTimeNeededToGetToBall_ms();
    }

    if (bestTime_ms[0] < bestTime_ms[1])
      bestPossessionTeamID = 0;
    else if (bestTime_ms[0] > bestTime_ms[1])
      bestPossessionTeamID = 1;
    else if (bestTime_ms[0] == bestTime_ms[1])
      bestPossessionTeamID = -1;
  }
}

void Match::CheckHumanoidCollisions() {
  std::vector<Player*> players;

  GetTeam(0)->GetActivePlayers(players);
  GetTeam(1)->GetActivePlayers(players);

  // outer vectors index == players[] index
  std::vector<std::vector<PlayerBounce>> playerBounces;

  // insert an empty entry for every player
  for (unsigned int i1 = 0; i1 < players.size(); i1++) {
    std::vector<PlayerBounce> bounce;
    playerBounces.push_back(bounce);
  }

  // check each combination of humanoids once
  for (unsigned int i1 = 0; i1 < players.size() - 1; i1++) {
    for (unsigned int i2 = i1 + 1; i2 < players.size(); i2++) {
      Vector3 tripVec1, tripVec2;
      CheckHumanoidCollision(players.at(i1), players.at(i2), playerBounces.at(i1),
                             playerBounces.at(i2));
    }
  }

  // do bouncy magic
  for (unsigned int i1 = 0; i1 < players.size(); i1++) {
    float totalForce = 0.0f;

    // if (playerBounces.at(i1).size() > 0) printf("  player %i.. ", players.at(i1)->GetID());

    for (unsigned int i2 = 0; i2 < playerBounces.at(i1).size(); i2++) {
      const PlayerBounce& bounce = playerBounces.at(i1).at(i2);
      totalForce += bounce.force;
    }

    if (totalForce > 0.0f) {
      // if (playerBounces.at(i1).size() > 0) printf("%f, %f; ", totalBias, multiplier);

      Vector3 bounceVec;
      for (unsigned int i2 = 0; i2 < playerBounces.at(i1).size(); i2++) {
        const PlayerBounce& bounce = playerBounces.at(i1).at(i2);
        bounceVec += (bounce.opp->GetMovement() - players.at(i1)->GetMovement()) * bounce.force *
                     (bounce.force / totalForce);

        // //SetGreenDebugPilon(bounce.opp->GetPosition() + bounce.opp->GetMovement());
        // if (players.at(i1)->GetTeamID() == 0) {
        //   SetRedDebugPilon(players.at(i1)->GetPosition() + players.at(i1)->GetMovement());
        // } else {
        //   SetGreenDebugPilon(players.at(i1)->GetPosition() + players.at(i1)->GetMovement());
        // }
      }

      // if (playerBounces.at(i1).size() > 0) printf("\n");
      //  okay, accumulated all, now distribute them in normalized fashion
      players.at(i1)->OffsetPosition(bounceVec * 0.01f * 1.0f);
      // printf("moving player %i\n", i1);
    }
  }
}

void Match::CheckHumanoidCollision(Player* p1, Player* p2, std::vector<PlayerBounce>& p1Bounce,
                                   std::vector<PlayerBounce>& p2Bounce) {
  float distanceFactor = 0.72f;
  float bouncePlayerRadius = 0.5f * distanceFactor;
  float similarPlayerRadius = 0.8f * distanceFactor;
  float similarExp = 0.2f;           // 0.8f;
  float similarForceFactor = 0.25f;  // 0.5f would be the full effect

  Vector3 p1pos = p1->GetPosition();
  Vector3 p2pos = p2->GetPosition();

  float distance = (p1pos - p2pos).GetLength();

  Vector3 p1movement = p1->GetMovement();
  Vector3 p2movement = p2->GetMovement();
  assert(p1movement.coords[2] == 0.0f);
  assert(p2movement.coords[2] == 0.0f);

  float bounceBias = 0.0f;
  Vector3 bounceVec;
  float p1backFacing = 0.5f;
  float p2backFacing = 0.5f;

  if (distance < bouncePlayerRadius * 2.0f ||
      distance < (bouncePlayerRadius + similarPlayerRadius) * 2.0f) {
    bounceVec = (p1pos - p2pos).GetNormalized(Vector3(0, -1, 0));

    /*
        // skew a bit so the bounce is mostly sideways from possession player - this way, players
       are more likely to walk side by side in ball battles instead of behind each other if (p1 ==
       GetDesignatedPossessionPlayer() || p2 == GetDesignatedPossessionPlayer()) {
          //radian angle = GetDesignatedPossessionPlayer()->GetDirectionVec().GetAngle2D();
          radian angle =
       GetBall()->GetMovement().Get2D().GetNormalized(GetDesignatedPossessionPlayer()->GetDirectionVec()).GetAngle2D();
          bounceVec.Rotate2D(-angle);
          bounceVec.coords[0] *= 0.5f;
          bounceVec.Rotate2D(angle);
          bounceVec.Normalize();
        }
    */

    // back facing
    Vector3 p1facing = p1->GetDirectionVec().GetRotated2D(p1->GetRelBodyAngle() * 0.7f);
    Vector3 p2facing = p2->GetDirectionVec().GetRotated2D(p2->GetRelBodyAngle() * 0.7f);
    p1backFacing = clamp(p1facing.GetDotProduct(bounceVec) * 0.5f + 0.5f, 0.0f,
                         1.0f);  // 0 .. 1 == worst .. best
    p2backFacing = clamp(p2facing.GetDotProduct(-bounceVec) * 0.5f + 0.5f, 0.0f, 1.0f);

    if (distance < bouncePlayerRadius * 2.0f) {
      bounceBias += p1backFacing * 0.8f;
      bounceBias -= p2backFacing * 0.8f;

      // velocity, faster is worse
      float p1velocity = p1->GetFloatVelocity();
      float p2velocity = p2->GetFloatVelocity();
      bounceBias -= clamp(((p1velocity - p2velocity) / sprintVelocity) * 0.2f, -0.2f, 0.2f);

      if (p1->TouchPending() && p1->GetCurrentFunctionType() == e_FunctionType_Interfere)
        bounceBias += 0.1f + 0.4f * p1->GetStat("technical_standingtackle");
      if (p1->TouchPending() && p1->GetCurrentFunctionType() == e_FunctionType_Sliding)
        bounceBias += 0.1f + 0.4f * p1->GetStat("technical_slidingtackle");
      if (p2->TouchPending() && p2->GetCurrentFunctionType() == e_FunctionType_Interfere)
        bounceBias -= 0.1f + 0.4f * p2->GetStat("technical_standingtackle");
      if (p2->TouchPending() && p2->GetCurrentFunctionType() == e_FunctionType_Sliding)
        bounceBias -= 0.1f + 0.4f * p2->GetStat("technical_slidingtackle");

      // problem is, once possession is lost (usually directly after ball is touched), bias may turn
      // around the other way. (well, maybe that's not a problem. dunno.) if (p1->HasPossession() ==
      // true) bounceBias -= 0.3f; if (p2->HasPossession() == true) bounceBias += 0.3f;

      if (p1 == GetDesignatedPossessionPlayer())
        bounceBias += 0.4f;
      if (p2 == GetDesignatedPossessionPlayer())
        bounceBias -= 0.4f;

      // closest to ball
      if (p1 == p1->GetTeam()->GetDesignatedTeamPossessionPlayer() &&
          p2 == p2->GetTeam()->GetDesignatedTeamPossessionPlayer()) {
        float p1BallDistance = (GetBall()->Predict(10).Get2D() - p1->GetPosition()).GetLength();
        float p2BallDistance = (GetBall()->Predict(10).Get2D() - p2->GetPosition()).GetLength();
        float ballDistanceDiffFactor =
            clamp(std::min(p2BallDistance, 1.2f) - std::min(p1BallDistance, 1.2f), -0.6f, 0.6f) *
            1.0f;  // std::min is cap so difference won't matter if ball is far away (so only used
                   // in battles about the ball)
        bounceBias += ballDistanceDiffFactor;
      }

      bounceBias += p1->GetStat("physical_balance") * 1.25f;
      bounceBias -= p2->GetStat("physical_balance") * 1.25f;
      bounceBias += p1->GetStat("physical_stamina") * 0.25f;
      bounceBias -= p2->GetStat("physical_stamina") * 0.25f;

      bounceBias = clamp(bounceBias, -1.0f, 1.0f);
      bounceBias *= 0.5f;

      // convert bounceBias to 0 .. 1 instead of -1 .. 1
      float bounceBias0to1 = bounceBias * 0.5f + 0.5f;
      // bounceBias0to1 = curve(bounceBias0to1, 0.5f); // more binary

      Vector3 offset1 = (p1pos - p2pos).GetNormalized(0) * (bouncePlayerRadius - distance * 0.5f) *
                        (1.0f - bounceBias0to1) * 2.0f;
      Vector3 offset2 = (p2pos - p1pos).GetNormalized(0) * (bouncePlayerRadius - distance * 0.5f) *
                        bounceBias0to1 * 2.0f;

      // slow down on contact
      /*
      Vector3 averageMomentum = (p1movement + p2movement) * 0.5f;
      offset1 -= averageMomentum * 0.001f;
      offset2 -= averageMomentum * 0.001f;
      */

      // make players snap to the side of opponents (rather, just a bit in front of them too)
      // todo: make less binary, and more based on stats. maybe make this whole push/pull thing a
      // separate system?

      if (GetDesignatedPossessionPlayer() == p2 && p2->HasPossession()) {
        Vector3 p2_leftside =
            p2pos + p2->GetDirectionVec().GetRotated2D(0.3f * pi) * bouncePlayerRadius * 2;
        Vector3 p2_rightside =
            p2pos + p2->GetDirectionVec().GetRotated2D(-0.3f * pi) * bouncePlayerRadius * 2;
        float p1_to_p2_left = (p1pos - p2_leftside).GetLength();
        float p1_to_p2_right = (p1pos - p2_rightside).GetLength();
        Vector3 p2side = p1_to_p2_left < p1_to_p2_right ? p2_leftside : p2_rightside;
        // SetYellowDebugPilon(p2side);
        offset1 +=
            (p2side - p1pos).GetNormalizedMax(0.01f) * p1->GetStat("physical_balance") * 0.3f;
      }

      else if (GetDesignatedPossessionPlayer() == p1 && p1->HasPossession()) {
        Vector3 p1_leftside =
            p1pos + p1->GetDirectionVec().GetRotated2D(0.3f * pi) * bouncePlayerRadius * 2;
        Vector3 p1_rightside =
            p1pos + p1->GetDirectionVec().GetRotated2D(-0.3f * pi) * bouncePlayerRadius * 2;
        float p2_to_p1_left = (p2pos - p1_leftside).GetLength();
        float p2_to_p1_right = (p2pos - p1_rightside).GetLength();
        Vector3 p1side = p2_to_p1_left < p2_to_p1_right ? p1_leftside : p1_rightside;
        // SetRedDebugPilon(p1side);
        offset2 +=
            (p1side - p2pos).GetNormalizedMax(0.01f) * p2->GetStat("physical_balance") * 0.3f;
      }

      // can not bump faster than sprint
      offset1.NormalizeMax(sprintVelocity * 0.01f);
      offset2.NormalizeMax(sprintVelocity * 0.01f);

      p1->OffsetPosition(offset1);
      p2->OffsetPosition(offset2);
    }

    // take over each others movement a bit (precalc phase)

    float similarBias = 0.0f;

    if (similarForceFactor > 0.0f && distance < (bouncePlayerRadius + similarPlayerRadius) * 2.0f) {
      float shellDistance = std::max(0.0f, distance - bouncePlayerRadius * 2.0f);

      bool verbose = false;
      if ((p1->GetDebug() || p2->GetDebug()) && verbose)
        printf("similarbias: ");

      similarBias += p1backFacing * 0.8f;
      similarBias -= p2backFacing * 0.8f;

      // velocity, faster is worse
      float p1velocity = p1->GetFloatVelocity();
      float p2velocity = p2->GetFloatVelocity();
      similarBias -= clamp(((p1velocity - p2velocity) / sprintVelocity) * 0.2f, -0.2f, 0.2f);

      if ((p1->GetDebug() || p2->GetDebug()) && verbose)
        printf("backfacing: %f; ", similarBias);

      if (p1 == GetDesignatedPossessionPlayer())
        similarBias += 0.6f;
      if (p2 == GetDesignatedPossessionPlayer())
        similarBias -= 0.6f;

      if ((p1->GetDebug() || p2->GetDebug()) && verbose)
        printf("designated: %f; ", similarBias);

      // closest to ball
      if (p1 == p1->GetTeam()->GetDesignatedTeamPossessionPlayer() &&
          p2 == p2->GetTeam()->GetDesignatedTeamPossessionPlayer()) {
        float p1BallDistance = (GetBall()->Predict(10).Get2D() - p1->GetPosition()).GetLength();
        float p2BallDistance = (GetBall()->Predict(10).Get2D() - p2->GetPosition()).GetLength();
        float ballDistanceDiffFactor =
            clamp(std::min(p2BallDistance, 1.2f) - std::min(p1BallDistance, 1.2f), -0.6f, 0.6f) *
            1.0f;  // std::min is cap so difference won't matter if ball is far away (so only used
                   // in battles about the ball)
        similarBias += ballDistanceDiffFactor;
      }

      if ((p1->GetDebug() || p2->GetDebug()) && verbose)
        printf("ball closeness: %f; ", similarBias);

      similarBias += p1->GetStat("physical_balance") * 1.0f;
      similarBias -= p2->GetStat("physical_balance") * 1.0f;

      if ((p1->GetDebug() || p2->GetDebug()) && verbose)
        printf("balance stat: %f; ", similarBias);

      similarBias = clamp(similarBias, -1.0f, 1.0f);
      similarBias *= 0.9f;

      if ((p1->GetDebug() || p2->GetDebug()) && verbose)
        printf("result: %f\n", similarBias);

      float similarForce = clamp(1.0f - (shellDistance / (similarPlayerRadius * 2.0f)), 0.0f, 1.0f);
      similarForce = pow(similarForce, similarExp);
      similarForce *= similarForceFactor;

      assert(similarForce >= 0.0f && similarForce <= 1.0f);

      float similarBias0to1 = similarBias * 0.5f + 0.5f;

      PlayerBounce player1Bounce;
      player1Bounce.opp = p2;
      player1Bounce.force = similarForce * (1.0f - similarBias0to1);
      p1Bounce.push_back(player1Bounce);

      PlayerBounce player2Bounce;
      player2Bounce.opp = p1;
      player2Bounce.force = similarForce * similarBias0to1;
      p2Bounce.push_back(player2Bounce);
    }

    // u b trippin?

    if (distance < bouncePlayerRadius * 2.0f) {
      bool verbose = false;
      if ((p1->GetDebug() || p2->GetDebug()) && verbose)
        printf("trip sensitivity: ");

      float p1sensitivity = 0.0f;
      float p2sensitivity = 0.0f;

      p1sensitivity += (1.0f - p1backFacing) * 1.0f;
      p2sensitivity += (1.0f - p2backFacing) * 1.0f;

      if ((p1->GetDebug() || p2->GetDebug()) && verbose)
        printf("backfacing: %f - %f; ", p1sensitivity, p2sensitivity);

      // velocity, faster is worse
      float p1velocity = p1->GetFloatVelocity();
      float p2velocity = p2->GetFloatVelocity();
      p1sensitivity += NormalizedClamp(p1velocity, idleVelocity, sprintVelocity) * 1.0f;
      p2sensitivity += NormalizedClamp(p2velocity, idleVelocity, sprintVelocity) * 1.0f;

      if ((p1->GetDebug() || p2->GetDebug()) && verbose)
        printf("velocity: %f - %f; ", p1sensitivity, p2sensitivity);

      if (p1->HasBestPossession() == true)
        p1sensitivity += 1.0f;
      if (p2->HasBestPossession() == true)
        p2sensitivity += 1.0f;

      if ((p1->GetDebug() || p2->GetDebug()) && verbose)
        printf("haspossession: %f - %f; ", p1sensitivity, p2sensitivity);

      float balanceWeight = 3.0f;
      p1sensitivity += (1.0f - p1->GetStat("physical_balance") * 1.0f) * balanceWeight;
      p2sensitivity += (1.0f - p2->GetStat("physical_balance") * 1.0f) * balanceWeight;

      if ((p1->GetDebug() || p2->GetDebug()) && verbose)
        printf("balance: %f - %f; ", p1sensitivity, p2sensitivity);

      p1sensitivity += clamp(p1->GetDecayingPositionOffsetLength() * 10.0f, 0.0f, 1.0f);
      p2sensitivity += clamp(p2->GetDecayingPositionOffsetLength() * 10.0f, 0.0f, 1.0f);

      if ((p1->GetDebug() || p2->GetDebug()) && verbose)
        printf("decposoffset: %f - %f", p1sensitivity, p2sensitivity);

      // penetration
      float penetrationWeight = 6.0f;
      float penetration = ((p1->GetPosition() + p1->GetMovement() * 0.03f) -
                           (p2->GetPosition() + p2->GetMovement() * 0.03f))
                              .GetLength();
      // if (p1->GetDebug() || p2->GetDebug()) printf("penetration: %f\n", pow(1.0f -
      // NormalizedClamp(penetration, 0.0f, bouncePlayerRadius * 2.0f), 0.4f));
      p1sensitivity +=
          pow(1.0f - NormalizedClamp(penetration, 0.0f, bouncePlayerRadius * 2.0f), 0.4f) *
          penetrationWeight;
      p2sensitivity +=
          pow(1.0f - NormalizedClamp(penetration, 0.0f, bouncePlayerRadius * 2.0f), 0.4f) *
          penetrationWeight;

      if ((p1->GetDebug() || p2->GetDebug()) && verbose)
        printf("penetration: %f - %f\n", p1sensitivity, p2sensitivity);

      // ball proximity (usually means: stability is less because we sacrifice balance to control
      // the ball)
      float p1BallDistance = (GetBall()->Predict(10).Get2D() - p1->GetPosition()).GetLength();
      float p2BallDistance = (GetBall()->Predict(10).Get2D() - p2->GetPosition()).GetLength();
      p1sensitivity += 1.0f - NormalizedClamp(p1BallDistance, 0.0f, 0.7f);
      p2sensitivity += 1.0f - NormalizedClamp(p2BallDistance, 0.0f, 0.7f);

      if ((p1->GetDebug() || p2->GetDebug()) && verbose)
        printf("ball proximity: %f - %f\n", p1sensitivity, p2sensitivity);

      // divided by elements active
      p1sensitivity /= 5.0f + balanceWeight + penetrationWeight;
      p2sensitivity /= 5.0f + balanceWeight + penetrationWeight;

      float trip0threshold = 0.38f;
      float trip1threshold = 0.48f;
      float trip2threshold = 0.58f;

      if (p1sensitivity > trip0threshold) {
        int tripType = 0;
        if (p1sensitivity > trip1threshold)
          tripType = 1;
        if (p1sensitivity > trip2threshold)
          tripType = 2;
        if (tripType > 0) {
          p1->TripMe((p1->GetMovement() * 0.1f + p2->GetMovement() * 0.06f + bounceVec * 1.0f)
                         .GetNormalized(bounceVec),
                     tripType);
          referee->TripNotice(p1, p2, tripType);
          p1->Injure(tripType * 0.04f);
          AddExcitementBoost(0.5f + tripType * 0.1f, 3000);
        }
      }
      if (p2sensitivity > trip0threshold) {
        int tripType = 0;
        if (p2sensitivity > trip1threshold)
          tripType = 1;
        if (p2sensitivity > trip2threshold)
          tripType = 2;
        if (tripType > 0) {
          p2->TripMe((p2->GetMovement() * 0.1f + p1->GetMovement() * 0.06f - bounceVec * 1.0f)
                         .GetNormalized(-bounceVec),
                     tripType);
          referee->TripNotice(p2, p1, tripType);
          p2->Injure(tripType * 0.04f);
          AddExcitementBoost(0.5f + tripType * 0.1f, 3000);
        }
      }

    }  // within either bump, similar or trip range
  }

  // check for tackling collisions

  int tackle = 0;
  if ((p1->GetCurrentFunctionType() == e_FunctionType_Sliding ||
       p1->GetCurrentFunctionType() == e_FunctionType_Interfere) &&
      p1->GetFrameNum() > 5 && p1->GetFrameNum() < 28)
    tackle += 1;
  if ((p2->GetCurrentFunctionType() == e_FunctionType_Sliding ||
       p2->GetCurrentFunctionType() == e_FunctionType_Interfere) &&
      p2->GetFrameNum() > 5 && p2->GetFrameNum() < 28)
    tackle += 2;
  if (distance < 2.0f && tackle > 0 && tackle < 3) {  // if tackle is 3, ignore both
    std::list<boost::intrusive_ptr<Geometry>> tacklerObjectList;
    std::list<boost::intrusive_ptr<Geometry>> victimObjectList;
    /*
    if (tackle == 0) { // todo: this way, p1 would have an advantage
      if (p1->GetCurrentFunctionType() == e_FunctionType_Trap ||
          p1->GetCurrentFunctionType() == e_FunctionType_ShortPass ||
          p1->GetCurrentFunctionType() == e_FunctionType_LongPass ||
          p1->GetCurrentFunctionType() == e_FunctionType_HighPass ||
          p1->GetCurrentFunctionType() == e_FunctionType_Shot ||
          p1->GetCurrentFunctionType() == e_FunctionType_Interfere) {
        p1->GetHumanoidNode()->GetObjects(e_ObjectType_Geometry, tacklerObjectList);
        p2->GetHumanoidNode()->GetObjects(e_ObjectType_Geometry, victimObjectList);
        p1action = true;
      }
      else if (p2->GetCurrentFunctionType() == e_FunctionType_Trap ||
               p2->GetCurrentFunctionType() == e_FunctionType_ShortPass ||
               p2->GetCurrentFunctionType() == e_FunctionType_LongPass ||
               p2->GetCurrentFunctionType() == e_FunctionType_HighPass ||
               p2->GetCurrentFunctionType() == e_FunctionType_Shot ||
               p2->GetCurrentFunctionType() == e_FunctionType_Interfere) {
        p2->GetHumanoidNode()->GetObjects(e_ObjectType_Geometry, tacklerObjectList);
        p1->GetHumanoidNode()->GetObjects(e_ObjectType_Geometry, victimObjectList);
        p2action = true;
      }
    }
    */
    if (tackle == 1) {
      p1->GetHumanoidNode()->GetObjects(e_ObjectType_Geometry, tacklerObjectList);
      p2->GetHumanoidNode()->GetObjects(e_ObjectType_Geometry, victimObjectList);
    }
    if (tackle == 2) {
      p2->GetHumanoidNode()->GetObjects(e_ObjectType_Geometry, tacklerObjectList);
      p1->GetHumanoidNode()->GetObjects(e_ObjectType_Geometry, victimObjectList);
    }

    // iterate through all body parts of tackler
    std::list<boost::intrusive_ptr<Geometry>>::iterator objIter = tacklerObjectList.begin();
    while (objIter != tacklerObjectList.end()) {
      AABB objAABB = (*objIter)->GetAABB();

      // make a tad smaller: AABBs are usually too large.
      objAABB.minxyz += 0.1f;
      objAABB.maxxyz -= 0.1f;

      std::list<boost::intrusive_ptr<Geometry>>::iterator victimIter = victimObjectList.begin();
      while (victimIter != victimObjectList.end()) {
        std::string bodyPartName = (*victimIter)->GetName();
        if (bodyPartName == "left_foot" || bodyPartName == "right_foot" ||
            bodyPartName == "left_lowerleg" || bodyPartName == "right_lowerleg"
            /*bodyPartName == "left_upperleg" || bodyPartName == "right_upperleg"*/) {
          if (objAABB.Intersects((*victimIter)->GetAABB())) {
            // printf("HIT: %s hits %s\n", (*objIter)->GetName().c_str(),
            // (*victimIter)->GetName().c_str());

            if (tackle == 1) {
              if (p1->GetFrameNum() > 10 && p1->GetFrameNum() < p1->GetFrameCount() - 6) {
                Vector3 tripVec = p2->GetDirectionVec();
                int tripType = 3;  // sliding
                if (p1->GetCurrentFunctionType() == e_FunctionType_Interfere)
                  tripType = 1;  // was 2
                p2->TripMe(tripVec, tripType);
                referee->TripNotice(p2, p1, tripType);
                AddExcitementBoost(tripType == 3 ? 0.55f : 0.35f, tripType == 3 ? 2200 : 1500);
              }
            }
            if (tackle == 2) {
              if (p2->GetFrameNum() > 10 && p2->GetFrameNum() < p2->GetFrameCount() - 6) {
                Vector3 tripVec = p1->GetDirectionVec();
                int tripType = 3;  // sliding
                if (p2->GetCurrentFunctionType() == e_FunctionType_Interfere)
                  tripType = 1;  // was 2
                p1->TripMe(tripVec, tripType);
                referee->TripNotice(p1, p2, tripType);
                AddExcitementBoost(tripType == 3 ? 0.55f : 0.35f, tripType == 3 ? 2200 : 1500);
              }
            }
            break;
          }
        }

        victimIter++;
      }

      objIter++;
    }
  }
}

void Match::CheckBallCollisions() {
  // todo: rewrite this function, this SHIT is UNREADABLE!!!111 olololololo

  // printf("%i - %i hihi\n", actualTime_ms, lastBodyBallCollisionTime_ms + 150);
  if (actualTime_ms <= lastBodyBallCollisionTime_ms + 150)
    return;

  std::vector<Player*> players;
  GetTeam(0)->GetActivePlayers(players);
  GetTeam(1)->GetActivePlayers(players);

  std::list<boost::intrusive_ptr<Geometry>> objectList;
  Vector3 bounceVec;
  float bias = 0.0;
  int bounceCount =
      0;  // this shit is shit, average properly in combination with bias or something like that
  float tackleBallExcitement = 0.0f;
  Player* collidingGoalie = nullptr;

  // printf("lasttouchbias: %f, isnul?: %s\n", GetLastTouchBias(200), GetLastTouchBias(200) == 0.0f
  // ? "true" : "false");
  for (int i = 0; i < (signed int)players.size(); i++) {
    bool biggestRatio = false;
    int teamID = players[i]->GetTeam()->GetID();

    int touchTimeThreshold_ms = 200;  // 700;
    float oppLastTouchBias = GetTeam(abs(teamID - 1))->GetLastTouchBias(touchTimeThreshold_ms);
    float lastTouchBias = players[i]->GetLastTouchBias(touchTimeThreshold_ms);
    float oppLastTouchBiasLong = GetTeam(abs(teamID - 1))->GetLastTouchBias(1600);

    if (lastTouchBias <= 0.01f &&
        oppLastTouchBias >
            0.01f /* && ballTowardsPlayer*/) {  // cannot collide if opp didn't recently touch ball
                                                // (we would be able to predict ball by then), or if
                                                // player itself already did (to overcome the
                                                // 'perpetuum collision' problem, and to allow for
                                                // 'controlled ball collisions' in humanoid class)

      bool collisionAnim = false;
      if (players[i]->GetCurrentFunctionType() == e_FunctionType_Movement ||
          players[i]->GetCurrentFunctionType() == e_FunctionType_Trip ||
          players[i]->GetCurrentFunctionType() == e_FunctionType_Sliding ||
          players[i]->GetCurrentFunctionType() == e_FunctionType_Interfere ||
          players[i]->GetCurrentFunctionType() == e_FunctionType_Deflect)
        collisionAnim = true;
      bool onlyWhenDirectionChangedUnexpectedly = false;
      if (players[i]->GetCurrentFunctionType() == e_FunctionType_Interfere ||
          players[i]->GetCurrentFunctionType() == e_FunctionType_Deflect)
        onlyWhenDirectionChangedUnexpectedly = true;

      bool directionChangedUnexpectedly = false;
      if (onlyWhenDirectionChangedUnexpectedly) {
        float unexpectedDistance =
            (GetMentalImage(players[i]->GetController()->GetReactionTime_ms() +
                            players[i]->GetFrameNum() * 10)
                 ->GetBallPrediction(1000) -
             GetBall()->Predict(1000))
                .GetLength();  // mental image from when the anim began
        if (unexpectedDistance > 0.5f)
          directionChangedUnexpectedly = true;
      }
      // todo: this is the temp workaround version
      // if (onlyWhenDirectionChangedUnexpectedly) directionChangedUnexpectedly = true;

      if (Verbose())
        if (players[i]->GetCurrentFunctionType() == e_FunctionType_Deflect) {
          printf("onlyWhenDirectionChangedUnexpectedly: %i, directionChangedUnexpectedly: %i\n",
                 onlyWhenDirectionChangedUnexpectedly, directionChangedUnexpectedly);
        }

      if (collisionAnim && !players[i]->HasUniquePossession() &&
          (onlyWhenDirectionChangedUnexpectedly == directionChangedUnexpectedly)) {
        float boundingBoxSizeOffset =
            -0.1f;  // fake a big AABB for more blocking fun, or a small one for less bouncy bounce
        if (!players[i]->HasPossession())
          boundingBoxSizeOffset += 0.03f;
        else
          boundingBoxSizeOffset -= 0.03f;

        if (players[i]->GetCurrentFunctionType() == e_FunctionType_Sliding ||
            players[i]->GetCurrentFunctionType() == e_FunctionType_Interfere) {
          boundingBoxSizeOffset += 0.1f;
        }
        if (players[i]->GetCurrentFunctionType() == e_FunctionType_Deflect) {
          boundingBoxSizeOffset += 0.2f;
        }

        if (((players[i]->GetPosition() + Vector3(0, 0, 0.8f)) - ball->Predict(0)).GetLength() <
            2.5f) {  // premature optimization is the root of all evil :D
          players[i]->GetHumanoidNode()->GetObjects(e_ObjectType_Geometry, objectList);

          std::list<boost::intrusive_ptr<Geometry>>::iterator objIter = objectList.begin();
          while (objIter != objectList.end()) {
            AABB objAABB = (*objIter)->GetAABB();
            float ballRadius = 0.11f + boundingBoxSizeOffset;
            if (objAABB.Intersects(ball->Predict(0), ballRadius)) {
              if (Verbose())
                printf("HIT: %s\n", (*objIter)->GetName().c_str());

              if (players[i] == players[i]->GetTeam()->GetDesignatedTeamPossessionPlayer() &&
                  GetLastTouchBias(200) < 0.01f) {  // todo: use reaction time stat

                players[i]->TriggerControlledBallCollision();

              } else {
                // todonow: average bouncevec and bias together per hit
                float movementBias = oppLastTouchBias * 0.8f + 0.2f;
                bounceVec += (ball->Predict(0) - (*objIter)->GetDerivedPosition())
                                     .GetNormalized(Vector3(0)) *
                                 movementBias +
                             players[i]->GetMovement() * (1.0f - movementBias);
                bounceCount++;
                players[i]->GetTeam()->SetLastTouchPlayer(players[i], e_TouchType_Accidental);
                if (players[i]->GetFormationEntry().role == e_PlayerRole_GK) {
                  const Vector3 gkPos = players[i]->GetPosition();
                  if (gkPos.coords[0] * players[i]->GetTeam()->GetSide() > pitchHalfW - 16.5f &&
                      fabs(gkPos.coords[1]) < 20.16f) {
                    collidingGoalie = players[i];
                  }
                }
                if (players[i]->GetCurrentFunctionType() == e_FunctionType_Sliding)
                  tackleBallExcitement = std::max(tackleBallExcitement, 0.35f);
                else if (players[i]->GetCurrentFunctionType() == e_FunctionType_Interfere)
                  tackleBallExcitement = std::max(tackleBallExcitement, 0.22f);
                Vector3 aabbCenter;
                objAABB.GetCenter(aabbCenter);
                bias += (1.0f - clamp(((ball->Predict(0) - aabbCenter).GetLength() - ballRadius) /
                                          objAABB.GetRadius(),
                                      0.0f, 1.0f)) *
                            0.9f +
                        0.1f;
              }
            }

            objIter++;
          }
        }
      }
    }
  }

  if (bias > 0.0f) {
    if (collidingGoalie && GetBallRetainer() == nullptr) {
      const float ballSpeed = ball->GetMovement().GetLength();
      const float ballZ = ball->Predict(0).coords[2];
      const bool canCatch =
          (ballSpeed < 20.5f) || (ballSpeed < 25.0f && ballZ < 1.85f && random(0.0f, 1.0f) < 0.45f);
      if (canCatch) {
        collidingGoalie->CastHumanoid()->SelectRetainAnim();
        collidingGoalie->GetTeam()->SetLastTouchPlayer(collidingGoalie,
                                                       e_TouchType_Intentional_Nonkicked);
        if (ballSpeed >= 14.5f && IsRecentShotThreat()) {
          ExtendShotDramaForSave(collidingGoalie->GetTeam()->GetID(),
                                 collidingGoalie->GetPosition(), true);
        }
        TriggerCommentary(CommentaryEvent::Save);
        AddExcitementBoost(0.45f, 2000);
        lastBodyBallCollisionTime_ms = actualTime_ms;
        return;
      }
      const float sideSign = (ball->Predict(0).coords[1] >= 0.0f) ? 1.0f : -1.0f;
      const float parrySpeed = clamp(ballSpeed * 0.24f + 2.0f, 3.8f, 9.8f);
      const Vector3 parryDir =
          Vector3(-collidingGoalie->GetTeam()->GetSide() * 0.42f, sideSign * 1.45f, 0.35f)
              .GetNormalized();
      ball->Touch(parryDir * parrySpeed);
      ball->SetRotation(0, 0, 0, 0.12f);
      ball->TriggerBallTouchSound(pow(NormalizedClamp(parrySpeed, 4.0f, 40.0f), 0.7f));
      if (ballSpeed >= 14.5f && IsRecentShotThreat()) {
        ExtendShotDramaForSave(collidingGoalie->GetTeam()->GetID(),
                               collidingGoalie->GetPosition(), false);
      }
      TriggerCommentary(CommentaryEvent::Save);
      AddExcitementBoost(0.45f, 2000);
      lastBodyBallCollisionTime_ms = actualTime_ms;
      return;
    }

    bounceVec /= (bounceCount * 1.0f);
    bounceVec.coords[2] *= 0.6f;
    bounceVec.Normalize();
    Vector3 currentMovement = ball->GetMovement();
    Vector3 fullCollisionVec = (bounceVec * 6.0f) +
                               (bounceVec * currentMovement.GetLength() * 0.6f) +
                               (currentMovement * -0.2f);
    bias = clamp(bias, 0.0f, 1.0f);
    bias = bias * 0.5f + 0.5f;
    Vector3 resultVector = fullCollisionVec * bias + currentMovement * (1.0f - bias);
    if (resultVector.GetLength() > currentMovement.GetLength())
      resultVector = resultVector.GetNormalized(0) * currentMovement.GetLength();
    // resultVector = resultVector.GetNormalized(0) * (currentMovement.GetLength() * 0.7f +
    // resultVector.GetLength() * 0.3f); // EXPERIMENT!
    resultVector *= 0.7f;

    ball->Touch(resultVector);
    ball->SetRotation(random(-30, 30), random(-30, 30), random(-30, 30), 0.5f * bias);
    ball->TriggerBallTouchSound(pow(NormalizedClamp(resultVector.GetLength(), 4.0f, 40.0f), 0.7f));

    if (tackleBallExcitement > 0.0f) {
      AddExcitementBoost(tackleBallExcitement, 1400);
      if (tackleBallExcitement >= 0.30f) {
        RumblePlayingPads(0.24f, 0.36f, 110);
      }
    }

    lastBodyBallCollisionTime_ms = actualTime_ms;
  }
}

void Match::FollowCamera(Quaternion& orientation, Quaternion& nodeOrientation, Vector3& position,
                         float& FOV, const Vector3& targetPosition, float zoom) {
  orientation.SetAngleAxis(0.4f * pi, Vector3(1, 0, 0));
  nodeOrientation.SetAngleAxis(targetPosition.GetAngle2D() + 1.5 * pi, Vector3(0, 0, 1));
  position = targetPosition -
             targetPosition.Get2D().GetNormalized(Vector3(0, -1, 0)) * 10 * (1.0f / zoom) +
             Vector3(0, 0, 3);
  FOV = 60.0f;
}

void Match::SetReplayCamera(int camType, const Vector3& target, float modifierValue) {
  switch (camType) {
    // default wide view
    case 0: {
      float zoom = 1.0f + modifierValue * 0.5f;
      cameraFOV = 30 * zoom;
      cameraNodePosition = Vector3(target.coords[0], target.coords[1] - 50.0f, 20.0f);
      cameraOrientation.SetAngleAxis(0.37f * pi, Vector3(1, 0, 0));
      cameraNodeOrientation = QUATERNION_IDENTITY;
      cameraNearCap = 20.0f;
      cameraFarCap = 250.0f;
    } break;

    // behind goal
    case 1: {
      signed int side = -1;
      if (target.coords[0] > 0)
        side = 1;
      float zoom = 1.0f + modifierValue * 0.5f;
      cameraNodePosition = Vector3(70 * side, -30, 20);
      float targetDist = clamp((cameraNodePosition - target).GetLength() / 100.0f, 0.2f, 1.0f);
      cameraFOV = (56 - targetDist * 50) * zoom;
      cameraOrientation.SetAngleAxis((0.3f + targetDist * 0.15f) * pi, Vector3(1, 0, 0));
      cameraNodeOrientation.SetAngleAxis((target - cameraNodePosition).GetAngle2D() + 1.5f * pi,
                                         Vector3(0, 0, 1));
      cameraNearCap = 20.0;
      cameraFarCap = 250.0;
    } break;

    // close, rotateable
    case 2: {
      radian rot = modifierValue * pi;
      cameraNodePosition = target + Vector3(sin(rot), cos(rot), 0.18f) * 10;
      cameraFOV = 30;
      cameraOrientation.SetAngleAxis(0.45f * pi, Vector3(1, 0, 0));
      cameraNodeOrientation.SetAngleAxis((target - cameraNodePosition).GetAngle2D() + 1.5f * pi,
                                         Vector3(0, 0, 1));
      cameraNearCap = 1.0;
      cameraFarCap = 250.0;
    } break;

    // birds-eye
    case 3: {
      cameraNodePosition = target + Vector3(0, 0, 40 + modifierValue * 20);
      cameraFOV = 30;
      cameraOrientation = QUATERNION_IDENTITY;
      cameraNodeOrientation = QUATERNION_IDENTITY;
      cameraNearCap = 10.0;
      cameraFarCap = 100.0;
    } break;

    default:
      break;
  }
}

int Match::GetReplaySize_ms() {
  return replaySize_ms;
}

int Match::GetReplayCamCount() {
  return 4;
}

void Match::ProcessReplayMessages() {
  replayState.Lock();
  if (replayState->dirty) {
    // printf("dirty replay state\n");
    ApplyReplayFrame(replayState->viewTime_ms);
    Vector3 replayTarget = GetBall()->GetBallGeom()->GetDerivedPosition();
    SetReplayCamera(replayState->cam, replayTarget, replayState->modifierValue);
    replayState->dirty = false;
  }
  replayState.Unlock();
}

void Match::PrepareGoalNetting() {
  // collect vertices into nettingMeshes[0..1]
  std::vector<MaterializedTriangleMesh>& triangleMesh =
      boost::static_pointer_cast<Geometry>(goalsNode->GetObject("goals"))
          ->GetGeometryData()
          ->GetResource()
          ->GetTriangleMeshesRef();

  for (unsigned int m = 0; m < triangleMesh.size(); m++) {
    for (int i = 0; i < triangleMesh.at(m).verticesDataSize / GetTriangleMeshElementCount();
         i += 3) {
      int goalID = -1;
      if (triangleMesh.at(m).vertices[i + 0] < -pitchHalfW - 0.06f)
        goalID = 0;  // don't catch woodwork, only netting.. DIRTY HAXX
      if (triangleMesh.at(m).vertices[i + 0] > pitchHalfW + 0.06f)
        goalID = 1;
      if (goalID >= 0) {
        nettingMeshesSrc[goalID].push_back(Vector3(triangleMesh.at(m).vertices[i + 0],
                                                   triangleMesh.at(m).vertices[i + 1],
                                                   triangleMesh.at(m).vertices[i + 2]));
        nettingMeshes[goalID].push_back(&(triangleMesh.at(m).vertices[i]));
      }
    }
  }
}

void Match::UpdateGoalNetting(bool ballTouchesNet) {
  nettingHasChanged = false;
  int sideID = (ball->GetBallGeom()->GetPosition().coords[0] < 0) ? 0 : 1;
  if (ballTouchesNet) {
    // find vertex closest to ball
    float shortestDistance = 100000.0f;
    // int shortestDistanceID = 0;
    for (unsigned int i = 0; i < nettingMeshes[sideID].size(); i++) {
      Vector3 vertex = nettingMeshesSrc[sideID][i];
      float distance = vertex.GetDistance(ball->GetBallGeom()->GetPosition());
      if (distance < shortestDistance) {
        shortestDistance = distance;
        // shortestDistanceID = i;
      }
    }

    // pull vertices towards ball - the closer, the more intense
    for (unsigned int i = 0; i < nettingMeshes[sideID].size(); i++) {
      const Vector3& vertex = nettingMeshesSrc[sideID][i];
      float falloffDistance = 4.0f;
      // float influenceBias = clamp(1.0f - (vertex.GetDistance(ball->GetBallGeom()->GetPosition())
      // - shortestDistance) / falloffDistance, 0.0f, 1.0f);
      float influenceBias =
          pow(clamp((shortestDistance + 0.0001f) /
                        (vertex.GetDistance(ball->GetBallGeom()->GetPosition()) + 0.0001f),
                    0.0f, 1.0f),
              1.5f);
      // net is stuck to woodwork so lay off there
      float woodworkTensionBiasInv = clamp(
          (fabs(ball->GetBallGeom()->GetPosition().coords[0]) - pitchHalfW) * 2.0f, 0.0f, 1.0f);
      influenceBias *= woodworkTensionBiasInv;
      // http://www.wolframalpha.com/input/?i=sin%28x+*+pi+-+0.5+*+pi%29+*+0.5+%2B+0.5+from+x+%3D+0+to+1
      influenceBias = sin(influenceBias * pi - 0.5f * pi) * 0.5f + 0.5f;
      if (influenceBias > 0.0f) {
        Vector3 result =
            vertex * (1.0f - influenceBias) + ball->GetBallGeom()->GetPosition() * influenceBias;
        static_cast<float*>(nettingMeshes[sideID][i])[0] = result.coords[0];
        static_cast<float*>(nettingMeshes[sideID][i])[1] = result.coords[1];
        static_cast<float*>(nettingMeshes[sideID][i])[2] = result.coords[2];
      }
    }
    resetNetting = true;  // make sure to reset next time
    nettingHasChanged = true;

  } else if (resetNetting) {  // smooth cloth settle back toward rest vertices
    bool anyMoved = false;
    for (int side = 0; side < 2; side++) {
      for (unsigned int i = 0; i < nettingMeshes[side].size(); i++) {
        float* dst = static_cast<float*>(nettingMeshes[side][i]);
        const Vector3& rest = nettingMeshesSrc[side][i];
        bool settled = true;
        for (int c = 0; c < 3; ++c) {
          const float diff = rest.coords[c] - dst[c];
          if (fabs(diff) > 0.003f) {
            dst[c] += diff * 0.16f;
            settled = false;
            anyMoved = true;
          } else {
            dst[c] = rest.coords[c];
          }
        }
        (void)settled;
      }
    }
    if (!anyMoved) {
      resetNetting = false;
    }
    nettingHasChanged = true;
  }
}

void Match::UploadGoalNetting() {
  if (nettingHasChanged) {
    boost::static_pointer_cast<Geometry>(goalsNode->GetObject("goals"))
        ->OnUpdateGeometryData(false);
  }
}

/*
void Match::AddMissingAnim(const MissingAnim &someAnim) {
  bool found = false;
  for (unsigned int i = 0; i < missingAnims.size(); i++) {
    if (someAnim == missingAnims.at(i)) {
      missingAnims.at(i).angleDifference = (missingAnims.at(i).angleDifference *
missingAnims.at(i).timesMissed + someAnim.angleDifference) / (missingAnims.at(i).timesMissed
+ 1.0f); missingAnims.at(i).timesMissed++; found = true; break;
    }
  }
  if (!found) {
    missingAnims.push_back(someAnim);
  }
}
*/
