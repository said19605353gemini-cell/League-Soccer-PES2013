#include "team.hpp"

#include <algorithm>

#include <SDL3/SDL.h>

#include "../gamedefines.hpp"
#include "../main.hpp"
#include "../utils.hpp"
#include "AIsupport/AIfunctions.hpp"
#include "loaders/ktx2loader.hpp"
#include "managers/resourcemanagerpool.hpp"
#include "match.hpp"
#include "playercontrolsettings.hpp"

Team::Team(int id, Match* match, TeamData* teamData) : id(id), match(match), teamData(teamData) {
  assert(id == 0 || id == 1);
  assert(teamData->GetPlayerNum() >= playerNum);  // does team have enough players?

  teamNode = boost::intrusive_ptr<Node>(new Node("team node #" + int_to_str(id)));
  teamNode->SetLocalMode(e_LocalMode_Absolute);
  match->GetDynamicNode()->AddNode(teamNode);

  teamController = std::make_unique<TeamAIController>(this);

  timeNeededToGetToBall_ms = 100;
  hasPossession = false;

  teamPossessionAmount = 1.0;
  fadingTeamPossessionAmount = 1.0;

  for (unsigned int i = 0; i < e_TouchType_SIZE; i++) {
    lastTouchPlayers[i] = 0;
  }
  lastTouchPlayer = 0;
  lastTouchType = e_TouchType_None;
}

Team::~Team() {}

void Team::Exit() {
  Hide2D();

  for (auto& humanGamer : humanGamers) {
    // std::unique_ptr will delete humanGamer
  }
  humanGamers.clear();
  for (auto& player : players) {
    // std::unique_ptr will delete player
  }
  players.clear();

  teamController.reset();

  playerNode->Exit();
  playerNode.reset();

  match->GetDynamicNode()->DeleteNode(teamNode);
}

void Team::InitPlayers(boost::intrusive_ptr<Node> fullbodyNode,
                       std::map<Vector3, Vector3>& colorCoords) {
  // first, load 1 instance of a player

  Log(e_Notice, "Team", "InitPlayers", "Loading player template instance");

  ObjectLoader loader;
  playerNode = loader.LoadObject(GetScene3D(), "media/objects/players/player.object");
  playerNode->SetName("player");
  playerNode->SetLocalMode(e_LocalMode_Absolute);

  activePlayerCount = playerNum;

  Log(e_Notice, "Team", "Team", "Creating players");

  // load all players in the team, even the players who sit on the bench. aww.
  for (int i = 0; i < static_cast<int>(teamData->GetPlayerNum()); i++) {
    PlayerData* playerData = teamData->GetPlayerData(i);
    auto playerPtr = std::make_unique<Player>(this, playerData);
    Player* player = playerPtr.get();
    // Add the player to 'players' before Activate(), since Activate() (via
    // Player::GetFormationEntry() -> Team::GetFormationEntry(playerID)) looks
    // the player up by scanning this same vector.
    players.push_back(std::move(playerPtr));

    if (i < activePlayerCount) {
      // activate playerCount players (the starting eleven, usually)
      std::string kitFilename;
      // printf("%i player id\n", player->GetID());
      if (teamData->GetFormationEntry(i).role != e_PlayerRole_GK) {
        kitFilename = ResolveImagePathWithKtx2(
            GetTeamData()->GetKitUrl() + "_kit_0" + int_to_str(kitNumber) + ".png");
        if (kitFilename.empty())
          kitFilename = ResolveImagePathWithKtx2((GetID() == 0) ? "media/textures/almost_white.png"
                                                                : "media/textures/almost_black.png");
      } else {
        kitFilename = ResolveImagePathWithKtx2("media/objects/players/textures/goalie_kit.png");
      }
      kit = ResourceManagerPool::GetInstance()
                .GetManager<Surface>(e_ResourceType_Surface)
                ->Fetch(kitFilename);
      player->Activate(playerNode, fullbodyNode, colorCoords, kit, match->GetAnimCollection());
    }
  }

  designatedTeamPossessionPlayer = players.at(0).get();
  UpdateTalismanCache();
}

signed int Team::GetSide() {
  signed int side;
  if (id == 0)
    side = -1;
  else
    side = 1;

  // -1 == left, 1 == right
  e_MatchPhase phase = match->GetMatchPhase();
  if (phase == e_MatchPhase_2ndHalf || phase == e_MatchPhase_2ndExtraTime)
    side *= -1;

  return side;
}

Player* Team::GetPlayer(int player_id) {
  for (auto& player : players) {
    if (player->GetID() == player_id) {
      return player.get();
    }
  }

  // id not found
  return nullptr;
}

PlayerData* Team::GetPlayerData(int playerID) {
  for (int i = 0; i < static_cast<int>(players.size()); i++) {
    if (players.at(i)->GetID() == playerID) {
      return teamData->GetPlayerData(i);
    }
  }

  assert(1 == 2);
  return nullptr;
}

FormationEntry Team::GetFormationEntry(int playerID) {
  for (int i = 0; i < static_cast<int>(players.size()); i++) {
    if (players.at(i)->GetID() == playerID) {
      return teamData->GetFormationEntry(i);
    }
  }

  assert(1 == 2);
  FormationEntry fail;
  return fail;
}

void Team::SetFormationEntry(int playerID, FormationEntry entry) {
  for (int i = 0; i < (signed int)players.size(); i++) {
    if (players.at(i)->GetID() == playerID) {
      teamData->SetFormationEntry(i, entry);
    }
  }
}

void Team::GetActivePlayers(std::vector<Player*>& activePlayers) {
  for (auto& player : players) {
    if (player->IsActive())
      activePlayers.push_back(player.get());
  }
}

void Team::AddHumanGamer(IHIDevice* hid, e_PlayerColor color) {
  auto humanGamer = std::make_unique<HumanGamer>(this, hid, color);

  if (const int lockedDatabaseID = teamData->GetLockedPlayerDatabaseID()) {
    for (const auto& player : players) {
      if (player->GetPlayerData()->GetDatabaseID() == lockedDatabaseID) {
        humanGamer->SetLockedPlayerID(player->GetID());
        printf("[career-squad] Controller locked to %s %s\n",
               player->GetPlayerData()->GetFirstName().c_str(),
               player->GetPlayerData()->GetLastName().c_str());
        break;
      }
    }
  }

  humanGamer->SetSelectedPlayerID(
      AI_GetClosestPlayer(this, match->GetBall()->Predict(0).Get2D(), true)->GetID());

  humanGamers.push_back(std::move(humanGamer));

  switchPriority.push_back(humanGamers.size() - 1);
  designatedTeamPossessionPlayer =
      AI_GetClosestPlayer(this, match->GetBall()->Predict(0).Get2D(), false);
}

void Team::DeleteHumanGamers() {
  humanGamers.clear();
  switchPriority.clear();
}

std::vector<HumanGamer*> Team::GetHumanGamers() const {
  std::vector<HumanGamer*> result;
  result.reserve(humanGamers.size());
  for (const auto& humanGamer : humanGamers) {
    result.push_back(humanGamer.get());
  }
  return result;
}

e_PlayerColor Team::GetPlayerColor(int playerID) {
  for (unsigned int h = 0; h < humanGamers.size(); h++) {
    if (humanGamers.at(h)->GetSelectedPlayerID() == playerID)
      return humanGamers.at(h)->GetPlayerColor();
  }
  return e_PlayerColor_Default;
}

bool Team::IsHumanControlled(int playerID) {
  for (unsigned int h = 0; h < humanGamers.size(); h++) {
    if (humanGamers.at(h)->GetSelectedPlayerID() == playerID)
      return true;
  }
  return false;
}

bool Team::HasPossession() const {
  return hasPossession;
}

bool Team::HasUniquePossession() const {
  return HasPossession() && !match->GetTeam(abs(id - 1))->HasPossession();
}

int Team::GetTimeNeededToGetToBall_ms() const {
  return timeNeededToGetToBall_ms;
}

signed int Team::GetBestPossessionPlayerID() {
  return GetBestPossessionPlayer()->GetID();
}

Player* Team::GetBestPossessionPlayer() {
  int bestTime_ms = 10000000;
  Player* bestPlayer = nullptr;
  for (unsigned int i = 0; i < players.size(); i++) {
    if (players.at(i)->IsActive()) {
      int time_ms = players.at(i)->GetTimeNeededToGetToBall_ms();
      if (time_ms < bestTime_ms) {
        bestTime_ms = time_ms;
        bestPlayer = players.at(i).get();
      }
    }
  }

  assert(bestPlayer);

  return bestPlayer;
}

float Team::GetTeamPossessionAmount() const {
  return teamPossessionAmount;
}

float Team::GetFadingTeamPossessionAmount() const {
  return fadingTeamPossessionAmount;
}

void Team::SetFadingTeamPossessionAmount(float value) {
  fadingTeamPossessionAmount = clamp(value, 0.5, 1.5);
}

void Team::SetLastTouchPlayer(Player* player, e_TouchType touchType) {
  lastTouchPlayers[touchType] = player;
  lastTouchPlayer = player;
  lastTouchType = touchType;
  player->SetLastTouchTime_ms(match->GetActualTime_ms());
  player->SetLastTouchType(lastTouchType);
  match->SetLastTouchTeamID(GetID(), touchType);
}

void Team::ResetSituation(const Vector3& focusPos) {
  timeNeededToGetToBall_ms = 100;
  hasPossession = false;

  teamPossessionAmount = 1.0f;
  fadingTeamPossessionAmount = 1.0f;

  for (unsigned int i = 0; i < e_TouchType_SIZE; i++) {
    lastTouchPlayers[i] = 0;
  }
  lastTouchPlayer = 0;
  lastTouchType = e_TouchType_None;

  designatedTeamPossessionPlayer = nullptr;
  for (unsigned int i = 0; i < players.size(); i++) {
    if (players.at(i)->IsActive()) {
      if (!designatedTeamPossessionPlayer)
        designatedTeamPossessionPlayer = players.at(i).get();
      players.at(i)->ResetSituation(focusPos);
    }
  }
  if (!designatedTeamPossessionPlayer && !players.empty())
    designatedTeamPossessionPlayer = players.at(0).get();

  GetController()->Reset();
}

void Team::ApplyAcademyLineup(const std::vector<AcademyPlayerSpawn>& spawns,
                              boost::intrusive_ptr<Node> fullbodyNode,
                              std::map<Vector3, Vector3>& colorCoords) {
  if (players.empty())
    return;
  if (spawns.empty()) {
    for (auto& pPtr : players) {
      if (pPtr && pPtr->IsActive())
        pPtr->Deactivate();
    }
    return;
  }

  Player* gkPlayer = nullptr;
  for (auto& p : players) {
    if (GetFormationEntry(p->GetID()).role == e_PlayerRole_GK) {
      gkPlayer = p.get();
      break;
    }
  }
  if (!gkPlayer)
    gkPlayer = players.at(0).get();

  const AcademyPlayerSpawn* gkSpawn = nullptr;
  std::vector<const AcademyPlayerSpawn*> outfieldSpawns;
  for (const auto& sp : spawns) {
    if (sp.isGoalie && !gkSpawn)
      gkSpawn = &sp;
    else
      outfieldSpawns.push_back(&sp);
  }

  auto ensureActive = [&](Player* p) {
    if (p->IsActive())
      return;
    std::string kitFilename;
    if (GetFormationEntry(p->GetID()).role != e_PlayerRole_GK) {
      kitFilename = ResolveImagePathWithKtx2(
          GetTeamData()->GetKitUrl() + "_kit_0" + int_to_str(kitNumber) + ".png");
      if (kitFilename.empty())
        kitFilename = ResolveImagePathWithKtx2((GetID() == 0) ? "media/textures/almost_white.png"
                                                              : "media/textures/almost_black.png");
    } else {
      kitFilename = ResolveImagePathWithKtx2("media/objects/players/textures/goalie_kit.png");
    }
    auto surfaceKit = ResourceManagerPool::GetInstance()
                          .GetManager<Surface>(e_ResourceType_Surface)
                          ->Fetch(kitFilename);
    p->Activate(playerNode, fullbodyNode, colorCoords, surfaceKit, match->GetAnimCollection());
  };

  std::vector<Player*> used;
  Player* designatedControlPlayer = nullptr;

  if (gkSpawn && gkPlayer) {
    ensureActive(gkPlayer);
    gkPlayer->ResetPosition(gkSpawn->position, gkSpawn->facingTarget);
    used.push_back(gkPlayer);
    if (gkSpawn->designatedControl)
      designatedControlPlayer = gkPlayer;
  }

  size_t spawnIdx = 0;
  for (auto& pPtr : players) {
    if (spawnIdx >= outfieldSpawns.size())
      break;
    Player* p = pPtr.get();
    if (p == gkPlayer && gkSpawn)
      continue;
    if (gkSpawn == nullptr && p == gkPlayer && outfieldSpawns.size() < players.size()) {
      if (GetFormationEntry(p->GetID()).role == e_PlayerRole_GK)
        continue;
    }
    ensureActive(p);
    const AcademyPlayerSpawn* sp = outfieldSpawns[spawnIdx++];
    p->ResetPosition(sp->position, sp->facingTarget);
    used.push_back(p);
    if (sp->designatedControl || !designatedControlPlayer)
      designatedControlPlayer = p;
  }

  for (auto& pPtr : players) {
    Player* p = pPtr.get();
    const bool keep = std::find(used.begin(), used.end(), p) != used.end();
    if (!keep && p->IsActive()) {
      p->Deactivate();
    }
  }

  activePlayerCount = static_cast<int>(used.size());
  lastTouchPlayer = nullptr;
  lastTouchType = e_TouchType_None;
  if (designatedControlPlayer)
    designatedTeamPossessionPlayer = designatedControlPlayer;
  else if (!used.empty())
    designatedTeamPossessionPlayer = used.front();

  for (auto& hg : humanGamers) {
    if (designatedTeamPossessionPlayer)
      hg->SetSelectedPlayerID(designatedTeamPossessionPlayer->GetID());
  }
  UpdateTalismanCache();
}

void Team::HumanGamersSelectAnyone() {
  // make sure all human gamers have a player selected

  if (match->IsInPlay()) {
    for (unsigned int i = 0; i < humanGamers.size(); i++) {
      if (humanGamers.at(i)->GetSelectedPlayerID() == -1) {
        int playerID =
            AI_GetClosestPlayer(this, match->GetBall()->Predict(0).Get2D(), true)->GetID();
        humanGamers.at(i)->SetSelectedPlayerID(playerID);
      }
    }
  }
}

void Team::SelectPlayer(Player* player) {
  // printf("trying to switch to %s\n", player->GetPlayerData()->GetLastName().c_str());
  // A gamer locked to one player (Player-mode careers) is never switched.
  if (AllowsAutomaticPlayerSelection(ReadConfiguredPlayerSwitchMode(*GetConfiguration())) &&
      !IsHumanControlled(player->GetID()) && humanGamers.size() != 0 &&
      humanGamers.at(*switchPriority.begin())->GetLockedPlayerID() == -1) {  // already selected
    humanGamers.at(*switchPriority.begin())->SetSelectedPlayerID(player->GetID());
    switchPriority.push_back(*switchPriority.begin());
    switchPriority.pop_front();
    if (Verbose())
      printf("switched player to %s\n", player->GetPlayerData()->GetLastName().c_str());
  }
  designatedTeamPossessionPlayer = player;
}

void Team::DeselectPlayer(Player* player) {
  for (unsigned int i = 0; i < humanGamers.size(); i++) {
    int selectedPlayerID = humanGamers.at(i)->GetSelectedPlayerID();
    if (selectedPlayerID == player->GetID()) {
      Player* somePlayer = AI_GetClosestPlayer(this, player->GetPosition(), true, player);
      if (somePlayer) {
        humanGamers.at(i)->SetSelectedPlayerID(somePlayer->GetID());
      } else {
        humanGamers.at(i)->SetSelectedPlayerID(-1);
      }
    }
  }
}

void Team::RelaxFatigue(float howMuch) {
  for (unsigned int i = 0; i < players.size(); i++) {
    if (players.at(i)->IsActive()) {
      players.at(i)->RelaxFatigue(howMuch);
    }
  }
}

void Team::Process() {
  if (!match->GetPause()) {
    const bool fullyManualSwitching = UsesFullyManualPlayerSwitching(*GetConfiguration());
    teamPossessionAmount =
        (float)(match->GetTeam(abs(GetID() - 1))->GetTimeNeededToGetToBall_ms() + 1500) /
        (float)(GetTimeNeededToGetToBall_ms() + 1500);
    float tmpFadingTeamPossessionAmount =
        fadingTeamPossessionAmount * 0.995f + clamp(teamPossessionAmount, 0.5f, 1.5f) * 0.005f;
    fadingTeamPossessionAmount += clamp(tmpFadingTeamPossessionAmount - fadingTeamPossessionAmount,
                                        -0.005f, 0.005f);  // maximum change per 10ms

    if (!match->IsInPlay() || match->IsInSetPiece() || match->GetBallRetainer() != 0) {
      if (match->GetBallRetainer() != 0) {
        fadingTeamPossessionAmount = teamPossessionAmount =
            (match->GetBallRetainer()->GetTeamID() == GetID()) ? 1.5f : 0.5f;
      } else {
        fadingTeamPossessionAmount = teamPossessionAmount =
            (match->GetBestPossessionTeamID() == GetID()) ? 1.5f : 0.5f;
      }
    }

    HumanGamersSelectAnyone();

    if (match->IsInPlay() && !match->IsInSetPiece()) {
      teamController->Process();

      if ((match->GetActualTime_ms() + 200 * id) % 400 == 0) {
        teamController->CalculateDynamicRoles();
        // printf("dynamic roles calc team %i\n", id);
      }

      if ((match->GetActualTime_ms() + 200 * id + 100) % 400 == 0) {
        teamController->CalculateManMarking();
        UpdateTalismanCache();
        // printf("man marking calc team %i\n", id);
      }
    }

    for (unsigned int i = 0; i < players.size(); i++) {
      if (players.at(i)->IsActive()) {
        players.at(i)->Process();
      }
    }

    if (match->IsInPlay()) {
      for (unsigned int i = 0; i < humanGamers.size(); i++) {
        // switch button
        int selectedPlayerID = humanGamers.at(i)->GetSelectedPlayerID();
        Player* selectedPlayer = nullptr;
        selectedPlayer = GetPlayer(selectedPlayerID);
        assert(selectedPlayer);

        const bool assistedSwitchAllowed =
            !(selectedPlayerID == GetBestPossessionPlayerID() &&
              selectedPlayerID == designatedTeamPossessionPlayer->GetID()) ||
            GetTeamPossessionAmount() < 1.0f;
        if (humanGamers.at(i)->GetHIDevice()->GetButton(e_ButtonFunction_Switch) &&
            !humanGamers.at(i)->GetHIDevice()->GetPreviousButtonState(e_ButtonFunction_Switch) &&
            ShouldSwitchOnPress(
                fullyManualSwitching ? PlayerSwitchMode::FullyManual : PlayerSwitchMode::Assisted,
                selectedPlayer->HasUniquePossession(), assistedSwitchAllowed)) {
          int targetPlayerID = -1;
          Player* targetPlayer = nullptr;

          // The keeper cannot be selected during play (unless passed to by a
          // teammate), so skip him here and fall through to the next candidate
          // instead of ignoring the press.
          Player* goalie = GetGoalie();
          auto selectable = [this, goalie](Player* candidate) {
            return candidate && candidate != goalie && !IsHumanControlled(candidate->GetID());
          };
          const bool ourBall = match->GetBestPossessionTeamID() == GetID();
          if (ourBall && selectable(designatedTeamPossessionPlayer)) {
            targetPlayer = designatedTeamPossessionPlayer;
          } else if (ourBall && selectable(GetBestPossessionPlayer())) {
            targetPlayer = GetBestPossessionPlayer();
          } else {
            targetPlayer = AI_GetBestSwitchTargetPlayer(
                match, this, humanGamers.at(i)->GetHIDevice()->GetDirection());
            if (!selectable(targetPlayer))
              targetPlayer = 0;
          }

          if (targetPlayer) {
            targetPlayerID = targetPlayer->GetID();
          }
          if (targetPlayerID != -1)
            humanGamers.at(i)->SetSelectedPlayerID(targetPlayerID);
        }
      }

    } else if (!fullyManualSwitching) {
      // make sure all human gamers don't have a player selected

      for (unsigned int i = 0; i < humanGamers.size(); i++) {
        if (humanGamers.at(i)->GetSelectedPlayerID() != -1) {
          humanGamers.at(i)->SetSelectedPlayerID(-1);
        }
      }
    }

    int designatedPlayerTime_ms = designatedTeamPossessionPlayer->GetTimeNeededToGetToBall_ms();
    Player* bestPlayer = GetBestPossessionPlayer();
    int oppTime_ms = match->GetTeam(abs(GetID() - 1))->GetTimeNeededToGetToBall_ms();
    if (designatedTeamPossessionPlayer != bestPlayer) {
      // switch only if other player is somewhat better, to overcome possession-chaos
      int bestPlayerTime_ms = bestPlayer->GetTimeNeededToGetToBall_ms();
      float timeRating = (float)(bestPlayerTime_ms + 500) / (float)(designatedPlayerTime_ms + 500);

      if (bestPlayer->HasPossession())
        timeRating *= 0.5f;
      if (designatedTeamPossessionPlayer->HasPossession())
        timeRating /= 0.5f;

      if (IsHumanControlled(bestPlayer->GetID()))
        timeRating *= 0.8f;
      if (IsHumanControlled(designatedTeamPossessionPlayer->GetID()))
        timeRating /= 0.8f;

      // current player can get to the ball before the closest opponent: less need to switch
      // if (GetID() == 0) printf("opptime: %i, designated time: %i\n", oppTime_ms,
      // designatedPlayerTime_ms);
      if (IsHumanControlled(bestPlayer->GetID()) == false &&
          designatedPlayerTime_ms < oppTime_ms - 100) {
        timeRating += 0.2f;
        timeRating *= 1.2f;
      }

      if (timeRating < 0.8f) {
        designatedTeamPossessionPlayer = bestPlayer;
      }
    }

    // printf("team id: %i, time: %i, other team id: %i, time: %i\n", GetID(),
    // GetTimeNeededToGetToBall_ms(), match->GetTeam(abs(GetID() - 1))->GetID(),
    // match->GetTeam(abs(GetID() - 1))->GetTimeNeededToGetToBall_ms());

    /*
      if (id == 0) {
        GetSmallDebugCircle1()->SetPosition(designatedTeamPossessionPlayer->GetPosition());
      } else {
        GetSmallDebugCircle2()->SetPosition(designatedTeamPossessionPlayer->GetPosition());
      }
    */
  }
}

void Team::PreparePutBuffers(unsigned long snapshotTime_ms) {
  for (unsigned int i = 0; i < players.size(); i++) {
    if (players.at(i)->IsActive()) {
      players.at(i)->PreparePutBuffers(snapshotTime_ms);
    }
  }
}

void Team::FetchPutBuffers(unsigned long putTime_ms) {
  for (unsigned int i = 0; i < players.size(); i++) {
    if (players.at(i)->IsActive()) {
      players.at(i)->FetchPutBuffers(putTime_ms);
    }
  }
}

void Team::Put() {
  for (unsigned int i = 0; i < players.size(); i++) {
    if (players.at(i)->IsActive()) {
      players.at(i)->Put();
    }
  }
}

void Team::Put2D() {
  for (unsigned int i = 0; i < players.size(); i++) {
    if (players.at(i)->IsActive()) {
      players.at(i)->Put2D();
    }
  }
}

void Team::Hide2D() {
  for (unsigned int i = 0; i < players.size(); i++) {
    if (players.at(i)->IsActive()) {
      players.at(i)->Hide2D();
    }
  }
}

void Team::UpdatePossessionStats() {
  for (unsigned int i = 0; i < players.size(); i++) {
    if (players.at(i)->IsActive()) {
      players.at(i)->UpdatePossessionStats();
    }
  }

  // possession?

  hasPossession = false;
  timeNeededToGetToBall_ms = 100000;
  for (int i = 0; i < (signed int)players.size(); i++) {
    if (players.at(i)->IsActive()) {
      if (players.at(i)->HasPossession())
        hasPossession = true;
      if (players.at(i)->GetTimeNeededToGetToBall_ms() < timeNeededToGetToBall_ms)
        timeNeededToGetToBall_ms = players.at(i)->GetTimeNeededToGetToBall_ms();
    }
  }
}

void Team::UpdateSwitch() {
  // lose turn on ball possession

  if (match->IsInPlay() && humanGamers.size() > 1) {
    int myTurn = *switchPriority.begin();
    if (humanGamers.at(myTurn)->GetSelectedPlayerID() ==
        match->GetDesignatedPossessionPlayer()->GetID()) {
      switchPriority.pop_front();
      switchPriority.push_back(myTurn);
    }
  }

  // Smart auto-switch to teammate closest to the ball's predicted position when defending
  // or chasing a loose ball that moved decisively away from the currently controlled player.
  if (match->IsInPlay() && !match->IsInSetPiece() && humanGamers.size() == 1 && !HasPossession()) {
    const Vector3 predictedBall2D = match->GetBall()->Predict(220).Get2D();
    Player* closest = AI_GetClosestPlayer(this, predictedBall2D, true);
    if (closest && closest->IsActive() && closest != GetGoalie() &&
        !IsHumanControlled(closest->GetID())) {
      const int curId = humanGamers.at(0)->GetSelectedPlayerID();
      Player* curPlayer = (curId >= 0) ? GetPlayer(curId) : nullptr;
      const float closestDist = (closest->GetPosition().Get2D() - predictedBall2D).GetLength();
      const float curDist =
          (curPlayer && curPlayer->IsActive())
              ? (curPlayer->GetPosition().Get2D() - predictedBall2D).GetLength()
              : 1000.0f;
      if (!curPlayer || !curPlayer->IsActive() || closestDist + 3.5f < curDist) {
        SelectPlayer(closest);
      }
    }
  }

  // if (GetID() == 0) printf("teamposs %f\n", GetTeamPossessionAmount());

  // team player in possession is not human selected

  if (match->IsInPlay() && humanGamers.size() > 0) {
    Player* pieceTaker =
        (match->IsInSetPiece() && teamController) ? teamController->GetPieceTaker() : nullptr;
    if (pieceTaker && pieceTaker->IsActive() && pieceTaker != GetGoalie()) {
      if (!IsHumanControlled(pieceTaker->GetID())) {
        SelectPlayer(pieceTaker);
      }
    } else if (!IsHumanControlled(designatedTeamPossessionPlayer->GetID()) &&
               (designatedTeamPossessionPlayer->HasUniquePossession() || match->IsInSetPiece())) {
      if (designatedTeamPossessionPlayer != GetGoalie()) {
        SelectPlayer(designatedTeamPossessionPlayer);
      }
    }
  }
}

Player* Team::GetGoalie() {
  for (unsigned int i = 0; i < players.size(); i++) {
    if (players.at(i)->IsActive()) {
      if (players.at(i)->GetFormationEntry().role == e_PlayerRole_GK)
        return players.at(i).get();
    }
  }

  return nullptr;
}

void Team::UpdateTalismanCache() {
  bool found = false;
  for (const auto& p : players) {
    if (p && p->IsActive() && p->HasPlayingStyle(PlayingStyleCard::P15_Talisman)) {
      found = true;
      break;
    }
  }
  hasActiveTalisman = found;
}

bool Team::GetShirtColour(int num, kitclash::Colour& colour) const {
  const std::string rawFilename = teamData->GetKitUrl() + "_kit_0" + int_to_str(num) + ".png";
  const std::string filename = ResolveImagePathWithKtx2(rawFilename);
  if (filename.empty())
    return false;
  SDL_Surface* loaded = LoadAnyImageSurface(filename);
  if (!loaded)
    return false;
  SDL_Surface* image = SDL_ConvertSurface(loaded, SDL_PIXELFORMAT_RGBA32);
  SDL_DestroySurface(loaded);
  if (!image)
    return false;

  // The front of the shirt fills the upper left of the kit texture; average
  // the opaque pixels in the middle of it.
  double sum[3] = {0, 0, 0};
  int count = 0;
  SDL_LockSurface(image);
  const int step = std::max(1, image->w / 128);
  for (int y = image->h * 15 / 100; y < image->h / 2; y += step) {
    const Uint8* row = static_cast<const Uint8*>(image->pixels) + y * image->pitch;
    for (int x = image->w / 10; x < image->w * 4 / 10; x += step) {
      const Uint8* pixel = row + x * 4;
      if (pixel[3] < 128)
        continue;
      for (int c = 0; c < 3; c++)
        sum[c] += pixel[c];
      count++;
    }
  }
  SDL_UnlockSurface(image);
  SDL_DestroySurface(image);
  if (count == 0)
    return false;
  colour = {static_cast<float>(sum[0] / count), static_cast<float>(sum[1] / count),
            static_cast<float>(sum[2] / count)};
  return true;
}

void Team::SetKitNumber(int num) {
  kitNumber = num;
  std::string kitNumberString = int_to_str(num);
  if (kitNumberString.size() < 2)
    kitNumberString = "0" + kitNumberString;
  std::string kitFilename =
      ResolveImagePathWithKtx2(GetTeamData()->GetKitUrl() + "_kit_" + kitNumberString + ".png");
  if (kitFilename.empty())
    kitFilename = ResolveImagePathWithKtx2(
        GetID() == 0 ? "media/textures/white.png" : "media/textures/black.png");

  // new kits on the block!
  boost::intrusive_ptr<Resource<Surface>> newKit = ResourceManagerPool::GetInstance()
                                                       .GetManager<Surface>(e_ResourceType_Surface)
                                                       ->Fetch(kitFilename);

  for (unsigned int i = 0; i < players.size(); i++) {
    if (players.at(i)->IsActive()) {
      if (players.at(i)->GetFormationEntry().role != e_PlayerRole_GK)
        players.at(i)->SetKit(newKit);
    }
  }

  kit = newKit;
}
