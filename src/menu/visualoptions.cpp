#include "visualoptions.hpp"

#include "../main.hpp"
#include "utils/localization.hpp"

using namespace blunted;

VisualOptionsPage::VisualOptionsPage(Gui2WindowManager* windowManager, const Gui2PageData& pageData)
    : Gui2Page(windowManager, pageData) {
  Gui2Frame* frame = new Gui2Frame(windowManager, "frame_visualoptions", 16, 18, 68, 64, true);
  this->AddView(frame);
  frame->Show();

  Gui2Caption* title = new Gui2Caption(windowManager, "caption_visualoptions", 2, 2, 64, 3.2f,
                                       TR("visualoptions_title"));
  title->SetColor(windowManager->GetStyle()->GetColor(e_DecorationType_Bright2));
  frame->AddView(title);
  title->Show();

  Gui2Grid* grid = new Gui2Grid(windowManager, "grid_visualoptions", 2, 8, 64, 50);

  kitSelectionPulldown[0] =
      new Gui2Pulldown(windowManager, "pulldown_visualoptions_kitselection_t1", 0, 0, 32, 3);
  Gui2Caption* kitSelectionCaption1 =
      new Gui2Caption(windowManager, "caption_visualoptions_kitselection_t1", 0, 0, 26, 3,
                      TRF("visualoptions_team_kit",
                          {GetGameTask()->GetMatch()->GetTeam(0)->GetTeamData()->GetName()}));
  kitSelectionPulldown[1] =
      new Gui2Pulldown(windowManager, "pulldown_visualoptions_kitselection_t2", 0, 0, 32, 3);
  Gui2Caption* kitSelectionCaption2 =
      new Gui2Caption(windowManager, "caption_visualoptions_kitselection_t2", 0, 0, 26, 3,
                      TRF("visualoptions_team_kit",
                          {GetGameTask()->GetMatch()->GetTeam(1)->GetTeamData()->GetName()}));

  kitSelectionPulldown[0]->AddEntry(TR("visualoptions_kit01"), "team1kit01");
  kitSelectionPulldown[0]->AddEntry(TR("visualoptions_kit02"), "team1kit02");
  kitSelectionPulldown[1]->AddEntry(TR("visualoptions_kit01"), "team2kit01");
  kitSelectionPulldown[1]->AddEntry(TR("visualoptions_kit02"), "team2kit02");
  kitSelectionPulldown[0]->SetSelected(GetGameTask()->GetMatch()->GetTeam(0)->GetKitNumber() - 1);
  kitSelectionPulldown[1]->SetSelected(GetGameTask()->GetMatch()->GetTeam(1)->GetKitNumber() - 1);
  kitSelectionPulldown[0]->sig_OnChange.connect(
      std::bind(&VisualOptionsPage::OnChangeKit, this, kitSelectionPulldown[0]));
  kitSelectionPulldown[1]->sig_OnChange.connect(
      std::bind(&VisualOptionsPage::OnChangeKit, this, kitSelectionPulldown[1]));

  Gui2Caption* timeOfDayCaption = new Gui2Caption(windowManager, "caption_visualoptions_timeofday",
                                                  0, 0, 26, 3, TR("match_timeofday"));
  timeOfDayButton = new Gui2Button(windowManager, "button_visualoptions_timeofday", 0, 0, 32, 3, "");
  timeOfDayButton->sig_OnClick.connect([this](...) { OnCycleTimeOfDay(); });

  Gui2Caption* weatherCaption = new Gui2Caption(windowManager, "caption_visualoptions_weather", 0, 0,
                                                26, 3, TR("match_weather"));
  weatherButton = new Gui2Button(windowManager, "button_visualoptions_weather", 0, 0, 32, 3, "");
  weatherButton->sig_OnClick.connect([this](...) { OnCycleWeather(); });

  Gui2Button* randomizeSunButton =
      new Gui2Button(windowManager, "button_visualoptions_randomizesun", 0, 0, 32, 3,
                     TR("visualoptions_randomize_sun"));
  randomizeSunButton->sig_OnClick.connect([this](...) { OnRandomizeSun(); });

  Gui2Caption* resCapCaption = new Gui2Caption(windowManager, "caption_visualoptions_rescap", 0, 0,
                                               26, 3, "Resolution");
  auto* resCapButton = new Gui2Button(windowManager, "button_visualoptions_rescap", 0, 0, 32, 3, "");
  auto updateResLabel = [resCapButton]() {
    int cap = GetConfiguration()->GetInt("graphics_res_cap", 720);
    if (cap == 540) resCapButton->SetCaption("540p (Fast)");
    else if (cap == 720) resCapButton->SetCaption("720p (Default)");
    else if (cap == 1080) resCapButton->SetCaption("1080p (HD)");
    else resCapButton->SetCaption("Native (Max)");
  };
  updateResLabel();
  resCapButton->sig_OnClick.connect([updateResLabel](...) {
    int cap = GetConfiguration()->GetInt("graphics_res_cap", 720);
    int next = (cap == 540) ? 720 : (cap == 720) ? 1080 : (cap == 1080) ? 0 : 540;
    GetConfiguration()->Set("graphics_res_cap", next);
    GetConfiguration()->SaveFile(GetConfigFilename());
    updateResLabel();
  });

  Gui2Button* backButton = new Gui2Button(windowManager, "button_visualoptions_back", 0, 0, 32, 3,
                                          Localization::GetInstance().Translate("action_back"));
  backButton->sig_OnClick.connect([this](...) { GoBack(); });

  grid->AddView(kitSelectionCaption1, 0, 0);
  grid->AddView(kitSelectionPulldown[0], 0, 1);
  grid->AddView(kitSelectionCaption2, 1, 0);
  grid->AddView(kitSelectionPulldown[1], 1, 1);
  grid->AddView(timeOfDayCaption, 2, 0);
  grid->AddView(timeOfDayButton, 2, 1);
  grid->AddView(weatherCaption, 3, 0);
  grid->AddView(weatherButton, 3, 1);
  grid->AddView(resCapCaption, 4, 0);
  grid->AddView(resCapButton, 4, 1);
  grid->AddView(randomizeSunButton, 5, 1);
  grid->AddView(backButton, 6, 1);

  frame->AddView(grid);
  grid->UpdateLayout(0.6f);
  grid->Show();

  RefreshEnvironmentButtons();

  kitSelectionPulldown[0]->SetFocus();

  this->Show();
}

VisualOptionsPage::~VisualOptionsPage() {}

void VisualOptionsPage::Process() {
  Gui2Page::Process();
  pes13::PollGui2Buttons(this, windowManager, buttonMouse);
}

void VisualOptionsPage::RefreshEnvironmentButtons() {
  Match* match = GetGameTask()->GetMatch();
  if (!match)
    return;
  const int tod = match->GetTimeOfDay();
  const int w = match->GetWeather();
  const char* todKey = tod == 1 ? "match_time_sunset" : (tod == 2 ? "match_time_night" : "match_time_day");
  const char* wKey = w == 1 ? "match_weather_overcast" : (w == 2 ? "match_weather_rainy" : "match_weather_clear");
  if (timeOfDayButton)
    timeOfDayButton->GetCaptionWidget()->SetCaption(TR(todKey));
  if (weatherButton)
    weatherButton->GetCaptionWidget()->SetCaption(TR(wKey));
}

void VisualOptionsPage::OnCycleTimeOfDay() {
  Match* match = GetGameTask()->GetMatch();
  if (!match)
    return;
  const int next = (match->GetTimeOfDay() + 1) % 3;
  match->SetMatchEnvironment(next, match->GetWeather());
  GetConfiguration()->SetInt("match_timeofday", next);
  GetConfiguration()->SaveFile(GetConfigFilename());
  RefreshEnvironmentButtons();
}

void VisualOptionsPage::OnCycleWeather() {
  Match* match = GetGameTask()->GetMatch();
  if (!match)
    return;
  const int next = (match->GetWeather() + 1) % 3;
  match->SetMatchEnvironment(match->GetTimeOfDay(), next);
  GetConfiguration()->SetInt("match_weather", next);
  GetConfiguration()->SaveFile(GetConfigFilename());
  RefreshEnvironmentButtons();
}

void VisualOptionsPage::OnRandomizeSun() {
  GetGameTask()->GetMatch()->SetRandomSunParams();
}

void VisualOptionsPage::OnChangeKit(Gui2Pulldown* pulldown) {
  int teamID = atoi(pulldown->GetSelected().substr(4, 1).c_str()) - 1;
  int kitNumber = atoi(pulldown->GetSelected().substr(8, 2).c_str());
  // printf("string, team id, kit number: %s, %i, %i\n", pulldown->GetSelected().c_str(), teamID,
  // kitNumber);
  GetGameTask()->GetMatch()->GetTeam(teamID)->SetKitNumber(kitNumber);
}
