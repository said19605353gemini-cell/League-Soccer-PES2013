#include "gametask.hpp"

#include "blunted.hpp"
#include "framework/scheduler.hpp"
#include "main.hpp"
#include "managers/resourcemanagerpool.hpp"
#include "managers/taskmanager.hpp"
#include "online/online_session.hpp"

void UploadFullbodyModel::Update() {
  for (unsigned int i = 0; i < geometryToUpload.size(); i++) {
    geometryToUpload.at(i)->OnUpdateGeometryData(false);
  }
}

GameTask::GameTask() {
  match = 0;
  menuScene = 0;

  // prohibits deletion of the scene before this object is dead
  scene3D = GetScene3D();
}

GameTask::~GameTask() {
  if (Verbose())
    printf("exiting gametask.. ");
  Exit();
  if (Verbose())
    printf("done\n");
}

void GameTask::Exit() {
  online::OnlineSession::GetInstance().Shutdown();
  Action(e_GameTaskMessage_StopMatch);
  Action(e_GameTaskMessage_StopMenuScene);

  ResourceManagerPool::GetInstance().CleanUp();

  scene3D.reset();
}

void GameTask::Action(e_GameTaskMessage message) {
  switch (message) {
    case e_GameTaskMessage_StartMatch: {
      if (Verbose())
        printf("*gametaskmessage: starting match\n");

      GetGraphicsSystem()->getPhaseMutex.lock();
      matchLifetimeMutex.lock();
      matchPutBufferMutex.lock();
      if (match) {
        Log(e_Warning, "GameTask", "Action",
            "StartMatch requested while an active match exists; stopping previous match first");
        matchLivePlaying_.store(false, std::memory_order_relaxed);
        match->Exit();
        delete match;
        match = 0;
        ResourceManagerPool::GetInstance().CleanUp();
      }
      matchPutBufferMutex.unlock();
      matchLifetimeMutex.unlock();

      MatchData* matchData = GetMenuTask()->GetMatchData();
      if (!matchData) {
        GetGraphicsSystem()->getPhaseMutex.unlock();
        Log(e_Warning, "GameTask", "Action", "StartMatch skipped: missing MatchData");
        break;
      }
      Match* tmpMatch = new Match(matchData, GetControllers());

      matchLifetimeMutex.lock();
      matchPutBufferMutex.lock();
      match = tmpMatch;
      matchLivePlaying_.store(match != nullptr && !match->GetPause(), std::memory_order_relaxed);
      GetScheduler()->ResetTaskSequenceTime("game");
      matchPutBufferMutex.unlock();
      matchLifetimeMutex.unlock();
      GetGraphicsSystem()->getPhaseMutex.unlock();
    } break;

    case e_GameTaskMessage_StopMatch:
      if (Verbose())
        printf("*gametaskmessage: stopping match\n");

      GetGraphicsSystem()->getPhaseMutex.lock();
      matchLifetimeMutex.lock();
      matchPutBufferMutex.lock();
      matchLivePlaying_.store(false, std::memory_order_relaxed);
      // assert(match);
      if (match) {
        match->Exit();
        delete match;
        match = 0;
        ResourceManagerPool::GetInstance().CleanUp();
      }
      matchPutBufferMutex.unlock();
      matchLifetimeMutex.unlock();
      GetGraphicsSystem()->getPhaseMutex.unlock();
      break;

    case e_GameTaskMessage_StartMenuScene:
      if (Verbose())
        printf("*gametaskmessage: starting menu scene\n");

      GetGraphicsSystem()->getPhaseMutex.lock();
      menuSceneLifetimeMutex.lock();
      assert(!menuScene);
      menuScene = new MenuScene();
      GetScheduler()->ResetTaskSequenceTime("game");
      menuSceneLifetimeMutex.unlock();
      GetGraphicsSystem()->getPhaseMutex.unlock();
      break;

    case e_GameTaskMessage_StopMenuScene:
      if (Verbose())
        printf("*gametaskmessage: stopping menu scene\n");

      GetGraphicsSystem()->getPhaseMutex.lock();
      menuSceneLifetimeMutex.lock();
      // assert(menuScene);
      if (menuScene) {
        delete menuScene;
        menuScene = 0;
      }
      menuSceneLifetimeMutex.unlock();
      GetGraphicsSystem()->getPhaseMutex.unlock();
      break;

    default:
      break;
  }
}

void GameTask::GetPhase() {
  // process messageQueue
  if (match)
    match->Get();
  if (menuScene)
    menuScene->Get();
}

void GameTask::ProcessPhase() {
  const auto& ctrls = GetControllers();
  const int localCtrlIdx = online::OnlineSession::GetInstance().GetLocalControllerIndex();
  IHIDevice* localCtrl =
      (!ctrls.empty() && localCtrlIdx >= 0 && localCtrlIdx < static_cast<int>(ctrls.size()))
          ? ctrls.at(localCtrlIdx)
          : (ctrls.empty() ? nullptr : ctrls.at(0));
  online::OnlineSession::GetInstance().TickGameLoop(localCtrl);

  for (unsigned int i = 0; i < GetControllers().size(); i++) {
    GetControllers().at(i)->Process();
  }

  if (match) {
    match->Process();
    matchLivePlaying_.store(!match->GetPause(), std::memory_order_relaxed);

    matchPutBufferMutex.lock();
    match->PreparePutBuffers();
    matchPutBufferMutex.unlock();
  } else {
    matchLivePlaying_.store(false, std::memory_order_relaxed);
  }

  if (menuScene) {
    menuScene->Process();
  }
}

void GameTask::PutPhase() {
  std::vector<boost::intrusive_ptr<UpdateFullbodyModel>> updateFullbodyModels;
  std::vector<boost::intrusive_ptr<UploadFullbodyModel>> uploadFullbodyModels;
  std::vector<PlayerBase*> playersToProcess;

  matchLifetimeMutex.lock();

  if (match) {
    matchPutBufferMutex.lock();
    match->FetchPutBuffers();
    matchPutBufferMutex.unlock();

    match->Put();

    std::vector<Player*> players;
    match->GetActiveTeamPlayers(0, players);
    match->GetActiveTeamPlayers(1, players);
    std::vector<PlayerBase*> officials;
    match->GetOfficialPlayers(officials);

    for (unsigned int i = 0; i < players.size(); i++) {
#ifdef GF_ANDROID_LITE
      if (match->GetPause() ||
          (players.at(i)->IsInCameraView() && players.at(i)->NeedsModelUpdate()))
        playersToProcess.push_back(players.at(i));
#else
      if (match->GetPause() || players.at(i)->NeedsModelUpdate())
        playersToProcess.push_back(players.at(i));
#endif
    }
    for (unsigned int i = 0; i < officials.size(); i++) {
#ifdef GF_ANDROID_LITE
      if (match->GetPause() ||
          (officials.at(i)->IsInCameraView() && officials.at(i)->NeedsModelUpdate()))
        playersToProcess.push_back(officials.at(i));
#else
      playersToProcess.push_back(officials.at(i));
#endif
    }

    // printf("%i players, %i threads.\n", playersToProcess.size(), threadCount);
    unsigned int playersPerThread = 7;
    unsigned int playerStartIndex = 0;
    while (playerStartIndex < playersToProcess.size()) {
      std::vector<PlayerBase*> playersToProcessInThread;
      for (unsigned int p = 0; p < playersPerThread; p++) {
        if (playerStartIndex + p >= playersToProcess.size())
          break;
        playersToProcessInThread.push_back(playersToProcess.at(playerStartIndex + p));
        // printf("adding player %i\n", playerStartIndex + p);
        //  unthreaded version: playersToProcess.at(playerStartIndex + p)->UpdateFullbodyModel();
      }
      playerStartIndex += playersPerThread;

      boost::intrusive_ptr<UpdateFullbodyModel> updateFullbodyModel(
          new UpdateFullbodyModel(playersToProcessInThread));
      updateFullbodyModels.push_back(updateFullbodyModel);
      TaskManager::GetInstance().EnqueueWork(updateFullbodyModel, true);
    }

    match->UploadGoalNetting();  // won't this block the whole process thing too? (opengl busy ==
                                 // wait, while mutex locked == no process)
  }

  for (unsigned int t = 0; t < updateFullbodyModels.size(); t++) {
    updateFullbodyModels.at(t)->Wait();
  }

  if (match) {
    unsigned int playersPerThread = 7;
    unsigned int playerStartIndex = 0;
    while (playerStartIndex < playersToProcess.size()) {
      std::vector<boost::intrusive_ptr<Geometry>> geometryToUploadInThread;
      for (unsigned int p = 0; p < playersPerThread; p++) {
        if (playerStartIndex + p >= playersToProcess.size())
          break;
        if (!playersToProcess.at(playerStartIndex + p)->UsesGpuSkinning()) {
          geometryToUploadInThread.push_back(boost::static_pointer_cast<Geometry>(
              playersToProcess.at(playerStartIndex + p)->GetFullbodyNode()->GetObject("fullbody")));
        }
      }
      playerStartIndex += playersPerThread;

      if (!geometryToUploadInThread.empty()) {
        boost::intrusive_ptr<UploadFullbodyModel> uploadFullbodyModel(
            new UploadFullbodyModel(geometryToUploadInThread));
        uploadFullbodyModels.push_back(uploadFullbodyModel);
        TaskManager::GetInstance().EnqueueWork(uploadFullbodyModel, true);
      }

      // working on: maybe we need to use the gfx system get pointer somewhere here? too tired to
      // analyse this now :p
    }

  }  // !match

  matchLifetimeMutex.unlock();

  menuSceneLifetimeMutex.lock();
  if (menuScene)
    menuScene->Put();
  menuSceneLifetimeMutex.unlock();
}
