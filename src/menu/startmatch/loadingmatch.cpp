#include "loadingmatch.hpp"

#include <filesystem>

#include "../../online/online_session.hpp"
#include "../pagefactory.hpp"
#include "../pes13_ui.hpp"
#include "main.hpp"
#include "utils/gui2/widgets/frame.hpp"
#include "utils/localization.hpp"

using namespace blunted;

namespace {

const char* kLoadingFallbackLogo = "media/menu/league.png";

std::string ResolveTeamLogo(const TeamData* teamData) {
  if (!teamData) {
    return kLoadingFallbackLogo;
  }
  return pes13::ResolveDbImage(teamData->GetLogoUrl());
}

}  // namespace

LoadingMatchPage::LoadingMatchPage(Gui2WindowManager* windowManager, const Gui2PageData& pageData)
    : Gui2Page(windowManager, pageData) {
  if (GetGameTask() && GetGameTask()->GetMatch() != nullptr) {
    Log(e_Warning, "LoadingMatchPage", "LoadingMatchPage",
        "Active match detected before loading new match; stopping previous match first");
    GetGameTask()->Action(e_GameTaskMessage_StopMatch);
  }
  if (online::OnlineSession::GetInstance().IsInOnlineMatch()) {
    const auto rm = online::OnlineSession::GetInstance().GetCurrentRoom();
    if (!rm.roomId.empty() && rm.roomId != "smoke_room") {
      pes13::ApplyOnlineRoomMatchSettings(rm, false);
    }
  }
  // logos
  MatchData* matchData = new MatchData(GetMenuTask()->GetTeamID(0), GetMenuTask()->GetTeamID(1),
                                       GetMenuTask()->TakePreMatchTeamData(0),
                                       GetMenuTask()->TakePreMatchTeamData(1));
  GetMenuTask()->SetMatchData(matchData);
  TeamData* teamData1 = matchData->GetTeamData(0);
  TeamData* teamData2 = matchData->GetTeamData(1);
  constexpr float kTeamLogoHeight = 12.5f;
  const float teamLogoWidth = windowManager->GetWidthPercentForHeight(kTeamLogoHeight, 1.0f);

  Gui2Frame* loadingPanel =
      new Gui2Frame(windowManager, "frame_loading_match", 18, 24, 64, 52, true);
  this->AddView(loadingPanel);
  loadingPanel->Show();

  Gui2Caption* header = new Gui2Caption(windowManager, "main_loading_header", 18, 28, 64, 4,
                                        Localization::GetInstance().Translate("loading_match_day"));
  header->SetPosition(50.0f - header->GetTextWidthPercent() * 0.5f, 28);
  this->AddView(header);
  header->Show();

  Gui2Caption* versus = new Gui2Caption(windowManager, "main_loading_versus", 47, 52, 6, 4, "VS");
  versus->SetPosition(50.0f - versus->GetTextWidthPercent() * 0.5f, 52);
  this->AddView(versus);
  versus->Show();

  Gui2Caption* status = new Gui2Caption(windowManager, "main_loading_status", 18, 68, 64, 3,
                                        Localization::GetInstance().Translate("loading_preparing"));
  status->SetPosition(50.0f - status->GetTextWidthPercent() * 0.5f, 68);
  this->AddView(status);
  status->Show();

  Gui2Caption* caption1 = new Gui2Caption(windowManager, "main_loading_team1caption", 20, 35, 40, 5,
                                          teamData1->GetName());
  float w = caption1->GetTextWidthPercent();
  caption1->SetPosition(30.0f - w * 0.5f, 35);
  this->AddView(caption1);
  Gui2Image* logo1 =
      new Gui2Image(windowManager, "main_loading_team1logo", 30.0f - teamLogoWidth * 0.5f, 48,
                    teamLogoWidth, kTeamLogoHeight);
  this->AddView(logo1);
  logo1->LoadImage(ResolveTeamLogo(teamData1));

  Gui2Caption* caption2 = new Gui2Caption(windowManager, "main_loading_team2caption", 60, 35, 40, 5,
                                          teamData2->GetName());
  w = caption2->GetTextWidthPercent();
  caption2->SetPosition(70.0f - w * 0.5f, 35);
  this->AddView(caption2);
  Gui2Image* logo2 =
      new Gui2Image(windowManager, "main_loading_team2logo", 70.0f - teamLogoWidth * 0.5f, 48,
                    teamLogoWidth, kTeamLogoHeight);
  this->AddView(logo2);
  logo2->LoadImage(ResolveTeamLogo(teamData2));

  caption1->Show();
  caption2->Show();
  logo1->Show();
  logo2->Show();

  this->SetFocus();

  this->Show();

  GetMenuTask()->SetActiveJoystickID(0);
  GetMenuTask()->EnableKeyboard();
  windowManager->GetPagePath()->Clear();

  sentStartGameSignal = false;
}

LoadingMatchPage::~LoadingMatchPage() {}

void LoadingMatchPage::Process() {
  Gui2Page::Process();

  if (!sentStartGameSignal) {
    sentStartGameSignal = true;
    // Allow one rendered loading frame, then release menu caches before 3D match setup.
    EnvironmentManager::GetInstance().Pause_ms(100);
    pes13::ClearSurfaceCache();
    GetMenuTask()->SetMenuAction(e_MenuAction_Game);
  }
}

void LoadingMatchPage::Close() {
  GetMenuTask()->ReleaseAllButtons();
  UserEventManager::GetInstance().ReleaseAllInputs();
  this->Exit();

  Properties properties;
  windowManager->GetPageFactory()->CreatePage((int)e_PageID_Game, properties, 0);

  delete this;
}
