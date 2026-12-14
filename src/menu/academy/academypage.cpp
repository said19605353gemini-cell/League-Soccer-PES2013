#include "academypage.hpp"

#include "../../gamedefines.hpp"
#include "../../main.hpp"
#include "../pagefactory.hpp"
#include "utils/gui2/widgets/frame.hpp"
#include "utils/localization.hpp"

FootballAcademyPage::FootballAcademyPage(Gui2WindowManager* windowManager,
                                         const Gui2PageData& pageData)
    : Gui2Page(windowManager, pageData) {
  Vector3 gold = windowManager->GetStyle()->GetColor(e_DecorationType_Bright2);
  Vector3 cyan = windowManager->GetStyle()->GetColor(e_DecorationType_Bright1);

  timeOfDay = clamp(GetConfiguration()->GetInt("match_timeofday", 0), 0, 2);
  weather = clamp(GetConfiguration()->GetInt("match_weather", 0), 0, 2);

  // Load clubs cleanly for drills (prefer user's seeded database clubs).
  if (GetDB()) {
    auto res = GetDB()->Query("select id, name from teams order by name");
    for (const auto& row : res->data) {
      if (row.size() >= 2)
        teams.emplace_back(row[0], row[1]);
    }
  }
  if (teams.empty()) {
    teams.emplace_back("1", "Home Club");
    teams.emplace_back("2", "Away Club");
  }
  homeTeamIdx = 0;
  awayTeamIdx = (teams.size() > 1) ? 1 : 0;

  // Header Banner
  Gui2Frame* headerFrame = new Gui2Frame(windowManager, "frame_acad_header", 3, 2, 94, 10, true);
  this->AddView(headerFrame);
  headerFrame->Show();

  Gui2Caption* headerTitle = new Gui2Caption(windowManager, "caption_acad_header", 2, 1.5f, 90,
                                             3.8f, TR("academy_page_title"));
  headerTitle->SetColor(gold);
  headerFrame->AddView(headerTitle);
  headerTitle->Show();

  Gui2Caption* headerSub = new Gui2Caption(windowManager, "caption_acad_sub", 2, 5.8f, 90, 2.4f,
                                           TR("academy_page_subtitle"));
  headerSub->SetColor(cyan);
  headerFrame->AddView(headerSub);
  headerSub->Show();

  // Left Panel: 11 GFootball Academy Scenarios
  Gui2Frame* listFrame = new Gui2Frame(windowManager, "frame_acad_list", 3, 14, 44, 74, true);
  this->AddView(listFrame);
  listFrame->Show();

  Gui2Caption* listTitle = new Gui2Caption(windowManager, "caption_acad_list_title", 2, 1.8f, 40,
                                           3.0f, TR("academy_list_header"));
  listTitle->SetColor(cyan);
  listFrame->AddView(listTitle);
  listTitle->Show();

  listGrid = new Gui2Grid(windowManager, "grid_acad_scenarios", 2, 6.2f, 40, 65);
  scenarioIds = GetAllAcademyScenarioIds();
  const std::string lastKey = GetConfiguration()->Get("academy_scenario", "");
  const FootballAcademyScenarioId lastParsed = ParseAcademyScenarioKey(lastKey);
  if (lastParsed != FootballAcademyScenarioId::None)
    selectedId = lastParsed;

  for (size_t i = 0; i < scenarioIds.size(); ++i) {
    const FootballAcademyScenario scen = BuildAcademyScenario(scenarioIds[i], pitchHalfW, pitchHalfH);
    const std::string label = std::to_string(i + 1) + ". " + TR(scen.titleLocaleKey);
    Gui2Button* btn =
        new Gui2Button(windowManager, "btn_acad_scen_" + std::to_string(i), 0, 0, 40, 4.6f, label);
    const FootballAcademyScenarioId id = scenarioIds[i];
    btn->sig_OnGainFocus.connect([this, id](Gui2Button*) { SelectScenario(id); });
    btn->sig_OnClick.connect([this, id](Gui2Button*) {
      SelectScenario(id);
      if (startBtn)
        startBtn->SetFocus();
    });
    listGrid->AddView(btn, static_cast<int>(i), 0);
    scenarioButtons.push_back(btn);
  }
  listGrid->UpdateLayout(0.35f, 0.35f, 0.35f, 0.35f);
  listFrame->AddView(listGrid);
  listGrid->Show();

  // Right Panel: Scenario Details, Teams, Environment & Launch
  Gui2Frame* infoFrame = new Gui2Frame(windowManager, "frame_acad_info", 49, 14, 48, 74, true);
  this->AddView(infoFrame);
  infoFrame->Show();

  detailTitle =
      new Gui2Caption(windowManager, "caption_acad_detail_title", 2, 2.0f, 44, 3.6f, "");
  detailTitle->SetColor(gold);
  infoFrame->AddView(detailTitle);
  detailTitle->Show();

  detailSpecs =
      new Gui2Caption(windowManager, "caption_acad_detail_specs", 2, 6.8f, 44, 2.6f, "");
  detailSpecs->SetColor(cyan);
  infoFrame->AddView(detailSpecs);
  detailSpecs->Show();

  detailDesc =
      new Gui2Text(windowManager, "text_acad_detail_desc", 2, 11.2f, 44, 21.0f, 2.5f, 64, "");
  infoFrame->AddView(detailDesc);
  detailDesc->Show();

  homeTeamBtn = new Gui2Button(windowManager, "btn_acad_home", 2, 34.5f, 44, 4.5f, "");
  homeTeamBtn->sig_OnClick.connect([this](Gui2Button*) { CycleHomeTeam(); });
  infoFrame->AddView(homeTeamBtn);
  homeTeamBtn->Show();

  awayTeamBtn = new Gui2Button(windowManager, "btn_acad_away", 2, 40.2f, 44, 4.5f, "");
  awayTeamBtn->sig_OnClick.connect([this](Gui2Button*) { CycleAwayTeam(); });
  infoFrame->AddView(awayTeamBtn);
  awayTeamBtn->Show();

  timeOfDayBtn = new Gui2Button(windowManager, "btn_acad_tod", 2, 46.0f, 14.0f, 4.5f, "");
  timeOfDayBtn->sig_OnClick.connect([this](Gui2Button*) { CycleTimeOfDay(); });
  infoFrame->AddView(timeOfDayBtn);
  timeOfDayBtn->Show();

  weatherBtn = new Gui2Button(windowManager, "btn_acad_weather", 17.0f, 46.0f, 14.0f, 4.5f, "");
  weatherBtn->sig_OnClick.connect([this](Gui2Button*) { CycleWeather(); });
  infoFrame->AddView(weatherBtn);
  weatherBtn->Show();

  keeperToggleBtn =
      new Gui2Button(windowManager, "btn_acad_keeper", 32.0f, 46.0f, 14.0f, 4.5f, "");
  keeperToggleBtn->sig_OnClick.connect([this](Gui2Button*) { ToggleKeeper(); });
  infoFrame->AddView(keeperToggleBtn);
  keeperToggleBtn->Show();

  startBtn =
      new Gui2Button(windowManager, "btn_acad_start", 2, 53.5f, 44, 5.6f, TR("academy_btn_start"));
  startBtn->sig_OnClick.connect([this](Gui2Button*) { LaunchScenario(); });
  infoFrame->AddView(startBtn);
  startBtn->Show();

  backBtn = new Gui2Button(windowManager, "btn_acad_back", 2, 61.2f, 44, 4.6f, TR("action_back"));
  backBtn->sig_OnClick.connect([this](Gui2Button*) { GoBack(); });
  infoFrame->AddView(backBtn);
  backBtn->Show();

  // Footer Bar
  Gui2Frame* footerFrame = new Gui2Frame(windowManager, "frame_acad_footer", 3, 90, 94, 7, true);
  this->AddView(footerFrame);
  footerFrame->Show();

  Gui2Caption* footerCaption = new Gui2Caption(windowManager, "caption_acad_footer", 2, 2.2f, 90,
                                               2.4f, TR("academy_footer_hint"));
  footerCaption->SetColor(cyan);
  footerFrame->AddView(footerCaption);
  footerCaption->Show();

  withKeeper = ScenarioHasGoalkeeper(BuildAcademyScenario(selectedId, pitchHalfW, pitchHalfH));
  UpdateDetailsPanel();
  UpdateMatchOptionCaptions();

  if (!scenarioButtons.empty()) {
    size_t focusIdx = 0;
    for (size_t i = 0; i < scenarioIds.size(); ++i) {
      if (scenarioIds[i] == selectedId) {
        focusIdx = i;
        break;
      }
    }
    scenarioButtons[focusIdx]->SetFocus();
  }

  this->Show();
}

FootballAcademyPage::~FootballAcademyPage() {}

void FootballAcademyPage::SelectScenario(FootballAcademyScenarioId id) {
  if (selectedId == id)
    return;
  selectedId = id;
  withKeeper = ScenarioHasGoalkeeper(BuildAcademyScenario(id, pitchHalfW, pitchHalfH));
  withKeeper = ScenarioHasGoalkeeper(BuildAcademyScenario(selectedId, pitchHalfW, pitchHalfH));
  UpdateDetailsPanel();
  UpdateMatchOptionCaptions();
}

void FootballAcademyPage::CycleHomeTeam() {
  if (teams.empty())
    return;
  homeTeamIdx = (homeTeamIdx + 1) % teams.size();
  if (teams.size() > 1 && homeTeamIdx == awayTeamIdx)
    homeTeamIdx = (homeTeamIdx + 1) % teams.size();
  UpdateMatchOptionCaptions();
}

void FootballAcademyPage::CycleAwayTeam() {
  if (teams.empty())
    return;
  awayTeamIdx = (awayTeamIdx + 1) % teams.size();
  if (teams.size() > 1 && awayTeamIdx == homeTeamIdx)
    awayTeamIdx = (awayTeamIdx + 1) % teams.size();
  UpdateMatchOptionCaptions();
}

void FootballAcademyPage::CycleTimeOfDay() {
  timeOfDay = (timeOfDay + 1) % 3;
  UpdateMatchOptionCaptions();
}

void FootballAcademyPage::CycleWeather() {
  weather = (weather + 1) % 3;
  UpdateMatchOptionCaptions();
}

void FootballAcademyPage::ToggleKeeper() {
  withKeeper = !withKeeper;
  withKeeper = ScenarioHasGoalkeeper(BuildAcademyScenario(selectedId, pitchHalfW, pitchHalfH));
  UpdateDetailsPanel();
  UpdateMatchOptionCaptions();
}

void FootballAcademyPage::UpdateDetailsPanel() {
  FootballAcademyScenario scen = BuildAcademyScenario(selectedId, pitchHalfW, pitchHalfH);
  SetAcademyGoalkeeperEnabled(scen, withKeeper, pitchHalfW, pitchHalfH);
  detailTitle->SetCaption(TR(scen.titleLocaleKey));
  detailSpecs->SetCaption(TRF(
      "academy_specs_format",
      {std::to_string(scen.attackersCount), std::to_string(scen.defendersCount),
       scen.lazyOpponents ? TR("academy_ai_lazy") : TR("academy_ai_active")}));
  detailDesc->ClearText();
  detailDesc->AddText(TR(scen.descLocaleKey));
}

void FootballAcademyPage::UpdateMatchOptionCaptions() {
  const std::string hName = teams.empty() ? "Home" : teams[homeTeamIdx].second;
  const std::string aName = teams.empty() ? "Away" : teams[awayTeamIdx].second;
  homeTeamBtn->SetCaption(TRF("academy_home_club", {hName}));
  awayTeamBtn->SetCaption(TRF("academy_away_club", {aName}));

  const char* todKey =
      (timeOfDay == 1) ? "match_time_sunset" : ((timeOfDay == 2) ? "match_time_night" : "match_time_day");
  const char* wKey =
      (weather == 1) ? "match_weather_overcast" : ((weather == 2) ? "match_weather_rainy" : "match_weather_clear");
  timeOfDayBtn->SetCaption(TR(todKey));
  weatherBtn->SetCaption(TR(wKey));
  if (keeperToggleBtn) {
    keeperToggleBtn->SetCaption(TR(withKeeper ? "academy_gk_on" : "academy_gk_off"));
  }
}

void FootballAcademyPage::LaunchScenario() {
  const FootballAcademyScenario scen = BuildAcademyScenario(selectedId, pitchHalfW, pitchHalfH);
  GetConfiguration()->Set("academy_scenario", scen.key);
  GetConfiguration()->SetBool("academy_with_gk", withKeeper);
  GetConfiguration()->SetInt("match_timeofday", timeOfDay);
  GetConfiguration()->SetInt("match_weather", weather);
  GetConfiguration()->SaveFile(GetConfigFilename());

  // Assign user's keyboard or primary gamepad to Home (-1) cleanly for the drill.
  const std::vector<IHIDevice*>& controllers = GetControllers();
  std::vector<SideSelection> sides;
  bool assigned = false;
  for (size_t i = 0; i < controllers.size(); ++i) {
    SideSelection side;
    side.controllerID = static_cast<int>(i);
    if (!assigned && controllers[i] && controllers[i]->GetDeviceType() == e_HIDeviceType_Keyboard) {
      side.side = -1;
      assigned = true;
    } else {
      side.side = 0;
    }
    sides.push_back(side);
  }
  if (!assigned && !sides.empty())
    sides[0].side = -1;
  GetMenuTask()->SetControllerSetup(sides);

  const std::string hId = teams.empty() ? "1" : teams[homeTeamIdx].first;
  const std::string aId = teams.empty() ? "2" : teams[awayTeamIdx].first;
  GetMenuTask()->SetTeamIDs(hId, aId);

  this->Exit();
  Properties properties;
  windowManager->GetPageFactory()->CreatePage((int)e_PageID_LoadingMatch, properties, 0);
  delete this;
}

void FootballAcademyPage::GoBack() {
  this->Exit();
  Properties properties;
  windowManager->GetPageFactory()->CreatePage((int)e_PageID_MainMenu, properties, 0);
  delete this;
}
