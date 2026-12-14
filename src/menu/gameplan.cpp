#include "gameplan.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>

#include "../main.hpp"
#include "mainmenu.hpp"
#include "pes13_ui.hpp"
#include "utils/localization.hpp"

using namespace blunted;

namespace {

struct FormationPresetDef {
  const char* labelKey;
  std::array<e_PlayerRole, playerNum> roles;
};

constexpr std::array<FormationPresetDef, 6> kFormationPresets = {{
    {"gameplan_form_442",
     {e_PlayerRole_GK, e_PlayerRole_LB, e_PlayerRole_CB, e_PlayerRole_CB, e_PlayerRole_RB,
      e_PlayerRole_LM, e_PlayerRole_CM, e_PlayerRole_CM, e_PlayerRole_RM, e_PlayerRole_CF,
      e_PlayerRole_CF}},
    {"gameplan_form_433",
     {e_PlayerRole_GK, e_PlayerRole_LB, e_PlayerRole_CB, e_PlayerRole_CB, e_PlayerRole_RB,
      e_PlayerRole_DM, e_PlayerRole_CM, e_PlayerRole_CM, e_PlayerRole_LM, e_PlayerRole_CF,
      e_PlayerRole_RM}},
    {"gameplan_form_4231",
     {e_PlayerRole_GK, e_PlayerRole_LB, e_PlayerRole_CB, e_PlayerRole_CB, e_PlayerRole_RB,
      e_PlayerRole_DM, e_PlayerRole_DM, e_PlayerRole_LM, e_PlayerRole_AM, e_PlayerRole_RM,
      e_PlayerRole_CF}},
    {"gameplan_form_352",
     {e_PlayerRole_GK, e_PlayerRole_CB, e_PlayerRole_CB, e_PlayerRole_CB, e_PlayerRole_LM,
      e_PlayerRole_DM, e_PlayerRole_CM, e_PlayerRole_AM, e_PlayerRole_RM, e_PlayerRole_CF,
      e_PlayerRole_CF}},
    {"gameplan_form_4141",
     {e_PlayerRole_GK, e_PlayerRole_LB, e_PlayerRole_CB, e_PlayerRole_CB, e_PlayerRole_RB,
      e_PlayerRole_DM, e_PlayerRole_LM, e_PlayerRole_CM, e_PlayerRole_CM, e_PlayerRole_RM,
      e_PlayerRole_CF}},
    {"gameplan_form_4312",
     {e_PlayerRole_GK, e_PlayerRole_LB, e_PlayerRole_CB, e_PlayerRole_CB, e_PlayerRole_RB,
      e_PlayerRole_CM, e_PlayerRole_DM, e_PlayerRole_CM, e_PlayerRole_AM, e_PlayerRole_CF,
      e_PlayerRole_CF}},
}};

// Engine axis convention (matches GetDefaultRolePosition & DB formation_xml):
// coords[0] = depth (-1.0 GK/CB .. +1.0 CF), coords[1] = width (+0.8 LB/LM .. -0.8 RB/RM)
Vector3 PresetPosForRole(e_PlayerRole role) {
  switch (role) {
    case e_PlayerRole_GK:
      return Vector3(-1.0f, 0.0f, 0.0f);
    case e_PlayerRole_LB:
      return Vector3(-0.70f, 0.74f, 0.0f);
    case e_PlayerRole_CB:
      return Vector3(-0.88f, 0.0f, 0.0f);
    case e_PlayerRole_RB:
      return Vector3(-0.70f, -0.74f, 0.0f);
    case e_PlayerRole_DM:
      return Vector3(-0.34f, 0.0f, 0.0f);
    case e_PlayerRole_LM:
      return Vector3(0.24f, 0.80f, 0.0f);
    case e_PlayerRole_CM:
      return Vector3(0.0f, 0.0f, 0.0f);
    case e_PlayerRole_RM:
      return Vector3(0.24f, -0.80f, 0.0f);
    case e_PlayerRole_AM:
      return Vector3(0.46f, 0.0f, 0.0f);
    case e_PlayerRole_CF:
      return Vector3(0.92f, 0.0f, 0.0f);
    default:
      return Vector3(0.0f, 0.0f, 0.0f);
  }
}

void GetActionButtonRect(int idx, float& x, float& y, float& w, float& h) {
  // 2x2 grid inside bottom-right (66..99%, 75..97%)
  const int row = idx / 2;
  const int col = idx % 2;
  x = 66.5f + col * 16.3f;
  y = 75.8f + row * 10.6f;
  w = 15.6f;
  h = 9.4f;
}

}  // namespace

GamePlanPage::GamePlanPage(Gui2WindowManager* windowManager, const Gui2PageData& pageData)
    : Gui2Page(windowManager, pageData) {
  isSelectable = true;
  teamID = clamp(pageData.properties->GetInt("teamID", 0), 0, 1);

  inLiveMatch = (GetGameTask() && GetGameTask()->GetMatch());
  canEditLineup = (!inLiveMatch || !IsReleaseVersion());

  if (inLiveMatch) {
    sidesData[0] = GetGameTask()->GetMatch()->GetTeam(0)->GetTeamData();
    sidesData[1] = GetGameTask()->GetMatch()->GetTeam(1)->GetTeamData();
  } else {
    sidesData[0] = GetMenuTask()->GetPreMatchTeamData(0);
    sidesData[1] = GetMenuTask()->GetPreMatchTeamData(1);
  }
  teamData = sidesData[teamID];
  if (!teamData) {
    teamID = 0;
    teamData = sidesData[0];
  }

  LoadTacticsList();

  canvas = new Gui2Image(windowManager, "image_pes13_gameplan", 0, 0, 100, 100);
  this->AddView(canvas);
  canvas->Show();

  this->SetFocus();
  this->Show();
  RenderCanvas();
}

GamePlanPage::~GamePlanPage() {}

std::string GamePlanPage::ComputeFormationLabel(TeamData* td) const {
  if (!td)
    return "4-2-3-1";
  int def = 0, dm = 0, mid = 0, am = 0, fwd = 0;
  for (int i = 1; i < 11; ++i) {
    switch (td->GetFormationEntry(i).role) {
      case e_PlayerRole_CB:
      case e_PlayerRole_LB:
      case e_PlayerRole_RB:
        ++def;
        break;
      case e_PlayerRole_DM:
        ++dm;
        break;
      case e_PlayerRole_CM:
      case e_PlayerRole_LM:
      case e_PlayerRole_RM:
        ++mid;
        break;
      case e_PlayerRole_AM:
        ++am;
        break;
      case e_PlayerRole_CF:
        ++fwd;
        break;
      default:
        break;
    }
  }
  if (dm == 2 && (mid + am) == 3 && fwd == 1)
    return int_to_str(def) + "-2-3-1";
  if (dm == 1 && mid == 4 && fwd == 1)
    return int_to_str(def) + "-1-4-1";
  if (am == 1 && (dm + mid) == 3 && fwd == 2)
    return int_to_str(def) + "-3-1-2";
  return int_to_str(def) + "-" + int_to_str(dm + mid + am) + "-" + int_to_str(fwd);
}

std::string GamePlanPage::ComputeTacticLabel(TeamData* td) const {
  if (!td)
    return TR("pes13_tactic_balanced");
  const float off = td->GetTactics().userProperties.GetReal("position_offense_depth_factor", 0.5f);
  const float ctr = td->GetTactics().userProperties.GetReal("counter_attack", 0.5f);
  if (off >= 0.62f)
    return TR("pes13_tactic_attack");
  if (ctr >= 0.62f)
    return TR("pes13_tactic_counter");
  return TR("pes13_tactic_balanced");
}

void GamePlanPage::LoadTacticsList() {
  tacticsItems.clear();
  if (!teamData)
    return;
  const Properties& userProps = teamData->GetTactics().userProperties;
  const map_Properties* propMap = userProps.GetProperties();
  if (!propMap)
    return;
  for (const auto& kv : *propMap) {
    TacticItem item;
    item.key = kv.first;
    item.label = teamData->GetTactics().humanReadableNames.Get(kv.first.c_str(), kv.first);
    item.value = clamp(userProps.GetReal(kv.first.c_str(), 0.5f), 0.0f, 1.0f);
    tacticsItems.push_back(item);
  }
}

void GamePlanPage::CommitTacticsToTeam() {
  if (!teamData)
    return;
  Properties& userProps = teamData->GetTacticsWritable().userProperties;
  for (const auto& item : tacticsItems) {
    userProps.Set(item.key.c_str(), item.value);
  }
  teamData->SaveTactics();
}

void GamePlanPage::ApplyFormationPreset(int presetIndex) {
  if (!teamData || presetIndex < 0 || presetIndex >= static_cast<int>(kFormationPresets.size()))
    return;
  const auto& roles = kFormationPresets[presetIndex].roles;
  for (int p = 0; p < playerNum; p++) {
    FormationEntry entry;
    entry.role = roles[p];
    entry.databasePosition = PresetPosForRole(roles[p]);
    int sameRoleIdx = 0;
    int sameRoleTotal = 0;
    for (int k = 0; k < playerNum; k++) {
      if (roles[k] == roles[p]) {
        if (k == p)
          sameRoleIdx = sameRoleTotal;
        sameRoleTotal++;
      }
    }
    if (sameRoleTotal > 1) {
      const float span = 0.56f;
      const float offset =
          span * 0.5f - span * (static_cast<float>(sameRoleIdx) / (sameRoleTotal - 1));
      entry.databasePosition.coords[1] =
          clamp(entry.databasePosition.coords[1] + offset, -0.88f, 0.88f);
    }
    entry.position = entry.databasePosition;
    teamData->SetFormationEntry(p, entry);
  }
  needsRedraw = true;
}

void GamePlanPage::CycleFormation() {
  formationPresetIdx = (formationPresetIdx + 1) % static_cast<int>(kFormationPresets.size());
  ApplyFormationPreset(formationPresetIdx);
  windowManager->PlayClickSound();
}

void GamePlanPage::SwitchEditingTeam(int newTeamID) {
  if (inLiveMatch)
    return;  // During a live match, stay locked to the requested team's board
  newTeamID = clamp(newTeamID, 0, 1);
  if (!sidesData[newTeamID] || newTeamID == teamID)
    return;
  teamID = newTeamID;
  teamData = sidesData[teamID];
  selectedPlayerIdx = 0;
  swapArmedTeam = -1;
  swapArmedIdx = -1;
  LoadTacticsList();
  windowManager->PlayClickSound();
  needsRedraw = true;
}

void GamePlanPage::ActivatePlayerSelection(int slot, int pIdx) {
  if (slot != teamID && !inLiveMatch) {
    SwitchEditingTeam(slot);
  }
  if (!teamData || pIdx < 0 || pIdx >= teamData->GetPlayerNum())
    return;
  selectedPlayerIdx = pIdx;

  if (!canEditLineup) {
    windowManager->PlayHoverSound();
    needsRedraw = true;
    return;
  }

  if (swapArmedTeam == teamID && swapArmedIdx >= 0) {
    if (swapArmedIdx != pIdx && swapArmedIdx < teamData->GetPlayerNum()) {
      PlayerData* p1 = teamData->GetPlayerData(swapArmedIdx);
      PlayerData* p2 = teamData->GetPlayerData(pIdx);
      const std::string name1 = p1->GetLastName();
      const std::string name2 = p2->GetLastName();
      const int id1 = p1->GetDatabaseID();
      const int id2 = p2->GetDatabaseID();
      teamData->SwitchPlayers(id1, id2);
      teamData->SaveLineup();
      lastSwapMessage = name1 + "  <->  " + name2;
      lastSwapTime_ms = EnvironmentManager::GetInstance().GetTime_ms();
      windowManager->PlayClickSound();
    } else {
      windowManager->PlayHoverSound();
    }
    swapArmedTeam = -1;
    swapArmedIdx = -1;
  } else {
    swapArmedTeam = teamID;
    swapArmedIdx = pIdx;
    windowManager->PlayClickSound();
  }
  needsRedraw = true;
}

void GamePlanPage::PerformAction(int actionIdx) {
  switch (actionIdx) {
    case 0:
      CycleFormation();
      break;
    case 1:
      tacticsOpen = !tacticsOpen;
      tacticsRow = 0;
      if (!tacticsOpen)
        CommitTacticsToTeam();
      windowManager->PlayClickSound();
      needsRedraw = true;
      break;
    case 2:
      if (!inLiveMatch)
        SwitchEditingTeam(1 - teamID);
      break;
    case 3:
      CommitTacticsToTeam();
      windowManager->PlayClickSound();
      GoBack();
      break;
    default:
      break;
  }
}

void GamePlanPage::RenderCanvas() {
  needsRedraw = false;
  hitNodes.clear();

  TTF_Font* font = windowManager->GetStyle()->GetFont(e_TextType_Default);

  pes13::DrawOnImage(canvas, [&](SDL_Surface* dst) {
    const int W = dst->w;
    const int H = dst->h;
    pes13::ClearSurface(dst, 6, 12, 24, 255);
    pes13::BlitImage(dst, "media/menu/backgrounds/stadium01.png", {0, 0, W, H}, false, 255);
    pes13::FillRectAlpha(dst, {0, 0, W, H}, 6, 10, 18, 95);

    // 1. Top Team Header Bar (Home Crest/Name left, LB/RB switch center, Away Crest/Name right)
    const int hdrY = static_cast<int>(H * 0.018f);
    const int hdrH = static_cast<int>(H * 0.064f);
    if (sidesData[0]) {
      const std::string hLogo = pes13::ResolveDbImage(sidesData[0]->GetLogoUrl());
      pes13::BlitImage(dst, hLogo, {static_cast<int>(W * 0.18f), hdrY + 2, hdrH - 4, hdrH - 4},
                       true, 255);
      pes13::DrawTextUTF8(
          dst, font, sidesData[0]->GetName(), static_cast<int>(W * 0.18f) + hdrH + 6, hdrY + 8,
          std::max(14, hdrH - 16),
          teamID == 0 ? SDL_Color{255, 224, 96, 255} : SDL_Color{225, 232, 244, 225},
          static_cast<int>(W * 0.22f), false, true);
    }
    if (sidesData[1]) {
      const std::string aLogo = pes13::ResolveDbImage(sidesData[1]->GetLogoUrl());
      pes13::BlitImage(dst, aLogo, {static_cast<int>(W * 0.525f), hdrY + 2, hdrH - 4, hdrH - 4},
                       true, 255);
      pes13::DrawTextUTF8(
          dst, font, sidesData[1]->GetName(), static_cast<int>(W * 0.525f) + hdrH + 6, hdrY + 8,
          std::max(14, hdrH - 16),
          teamID == 1 ? SDL_Color{255, 224, 96, 255} : SDL_Color{225, 232, 244, 225},
          static_cast<int>(W * 0.22f), false, true);
    }
    if (!inLiveMatch && sidesData[0] && sidesData[1]) {
      const SDL_Rect swRect{static_cast<int>(W * 0.445f), hdrY + 6, static_cast<int>(W * 0.110f),
                            hdrH - 12};
      pes13::DrawBevelPill(dst, swRect, {44, 62, 92, 235}, {18, 28, 44, 242},
                           {0, 198, 255, 220}, 1);
      pes13::DrawTextUTF8(dst, font,
                          "LB  " + int_to_str(teamID + 1) + "/2  RB",
                          swRect.x + swRect.w / 2, swRect.y + 4, std::max(11, swRect.h - 9),
                          {240, 248, 255, 255}, swRect.w - 10, true, true);
    }

    // 2. Left & Right Bench Lists + Center-Left & Center-Right Tactical Pitches (Screenshot 3!)
    const int boardY = static_cast<int>(H * 0.092f);
    const int boardH = static_cast<int>(H * 0.642f);

    const float pitchXFrac[2] = {0.180f, 0.505f};
    const float pitchWFrac = 0.315f;
    const float benchXFrac[2] = {0.010f, 0.825f};
    const float benchWFrac = 0.165f;

    for (int side = 0; side < 2; ++side) {
      TeamData* td = sidesData[side];
      if (!td)
        continue;
      const bool isEditingSide = (side == teamID);

      // Bench column (slots 11..22)
      const int bx = static_cast<int>(W * benchXFrac[side]);
      const int bw = static_cast<int>(W * benchWFrac);
      pes13::FillRectAlpha(dst, {bx, boardY, bw, boardH}, 14, 20, 32, isEditingSide ? 185 : 135);
      pes13::DrawRectBorder(dst, {bx, boardY, bw, boardH}, 1, 66, 86, 118, 170);

      const int totalPlayers = td->GetPlayerNum();
      const int maxSubs = std::min(12, std::max(0, totalPlayers - 11));
      const int rowH = std::max(20, (boardH - 12) / 12);
      for (int s = 0; s < maxSubs; ++s) {
        const int pIdx = 11 + s;
        PlayerData* pd = td->GetPlayerData(pIdx);
        const pes13::PlayerStats4 ps = pes13::ComputePlayerStats(pd);
        const int ry = boardY + 6 + s * rowH;
        const bool sel = (isEditingSide && selectedPlayerIdx == pIdx);
        const bool armed = (swapArmedTeam == side && swapArmedIdx == pIdx);
        const bool hov = (hoveredSide == side && hoveredPlayerIdx == pIdx);

        if (armed) {
          pes13::FillRectAlpha(dst, {bx + 2, ry, bw - 4, rowH - 2}, 210, 148, 16, 225);
        } else if (sel || hov) {
          pes13::FillRectAlpha(dst, {bx + 2, ry, bw - 4, rowH - 2}, 24, 114, 204, 205);
        }

        // OVR + white ball/dot
        pes13::DrawTextUTF8(dst, font, int_to_str(ps.ovr), bx + 6, ry + 1, rowH - 6,
                            {220, 232, 248, 240}, 28, false, true);
        const e_PlayerRole role =
            pd->GetRoles().empty() ? e_PlayerRole_CM : pd->GetRoles().front();
        const SDL_Color rc = pes13::RoleBadgeColor(role);
        pes13::FillRectAlpha(dst, {bx + 32, ry + 2, 28, rowH - 6}, rc.r, rc.g, rc.b, 230);
        pes13::DrawTextUTF8(dst, font, pes13::TurkishRoleTag(role), bx + 46, ry + 2, rowH - 8,
                            {14, 16, 20, 255}, 26, true, false);
        pes13::DrawTextUTF8(dst, font, pd->GetLastName(), bx + 64, ry + 1, rowH - 5,
                            {245, 250, 255, 255}, bw - 68, false, true);

        hitNodes.push_back({side, pIdx, static_cast<float>(bx) * 100.0f / W,
                            static_cast<float>(ry) * 100.0f / H,
                            static_cast<float>(bw) * 100.0f / W,
                            static_cast<float>(rowH) * 100.0f / H});
      }

      // Vertical green tactical pitch
      const int px = static_cast<int>(W * pitchXFrac[side]);
      const int pw = static_cast<int>(W * pitchWFrac);
      pes13::BlitImage(dst, "media/menu/pes13/pitch_vertical.png", {px, boardY, pw, boardH}, false,
                       isEditingSide ? 255 : 210);
      if (isEditingSide)
        pes13::DrawRectBorder(dst, {px, boardY, pw, boardH}, 2, 0, 210, 255, 235);

      // Top-right tactic label + bottom-right formation label on pitch (Screenshot 3!)
      pes13::DrawTextUTF8(dst, font, ComputeTacticLabel(td), px + pw - 148, boardY + 10,
                          std::max(12, static_cast<int>(H * 0.024f)), {250, 255, 240, 245}, 136,
                          false, true);
      pes13::DrawTextUTF8(dst, font, ComputeFormationLabel(td), px + pw - 104,
                          boardY + boardH - std::max(24, static_cast<int>(H * 0.044f)),
                          std::max(16, static_cast<int>(H * 0.036f)), {255, 255, 255, 255}, 92,
                          false, true);

      // 11 Starters plotted on vertical pitch (GK inside goalmouth at bottom, CF at top)
      const int starters = std::min(11, td->GetPlayerNum());
      for (int p = 0; p < starters; ++p) {
        FormationEntry fe = td->GetFormationEntry(p);
        PlayerData* pd = td->GetPlayerData(p);
        const pes13::PlayerStats4 ps = pes13::ComputePlayerStats(pd);
        // coords[1]: +left wing .. -right wing -> nx 0.14 (left) .. 0.86 (right)
        // coords[0]: -1.0 defense .. +1.0 attack -> ny 0.76 (CB line) .. 0.15 (CF top)
        float nx = std::clamp(0.50f - fe.databasePosition.coords[1] * 0.36f, 0.14f, 0.86f);
        float ny = std::clamp(0.455f - fe.databasePosition.coords[0] * 0.295f, 0.145f, 0.755f);
        const bool isGK = (fe.role == e_PlayerRole_GK || p == 0);
        if (isGK) {
          nx = 0.50f;
          ny = 0.875f;  // Clearly positioned in the goal / 6-yard area above bottom goal line
        }
        const int cx = px + static_cast<int>(nx * pw);
        const int cy = boardY + static_cast<int>(ny * boardH);

        const bool sel = (isEditingSide && selectedPlayerIdx == p);
        const bool armed = (swapArmedTeam == side && swapArmedIdx == p);
        const bool hov = (hoveredSide == side && hoveredPlayerIdx == p);

        if (armed) {
          pes13::DrawCircleFilled(dst, cx, cy, 14, {255, 198, 24, 248});
        } else if (sel || hov) {
          pes13::DrawCircleFilled(dst, cx, cy, 13, {0, 212, 255, 245});
        }
        const SDL_Color nodeCol =
            isGK ? (isEditingSide ? SDL_Color{255, 196, 44, 255} : SDL_Color{226, 174, 48, 240})
                 : (isEditingSide ? SDL_Color{250, 252, 255, 255} : SDL_Color{216, 224, 232, 240});
        pes13::DrawCircleFilled(dst, cx, cy, 7, nodeCol);

        // OVR above node + colored role pill & surname below
        pes13::DrawTextUTF8(dst, font, int_to_str(ps.ovr), cx, cy - 22, 13,
                            {255, 248, 190, 255}, 40, true, true);
        const SDL_Color rc = pes13::RoleBadgeColor(fe.role);
        pes13::FillRectAlpha(dst, {cx - 17, cy + 8, 34, 13}, rc.r, rc.g, rc.b, 240);
        pes13::DrawTextUTF8(dst, font, pes13::TurkishRoleTag(fe.role), cx, cy + 8, 11,
                            {16, 18, 22, 255}, 32, true, false);
        pes13::DrawTextUTF8(dst, font, pd->GetLastName(), cx, cy + 21, 13,
                            {255, 255, 255, 255}, 96, true, true);

        hitNodes.push_back({side, p, static_cast<float>(cx - 34) * 100.0f / W,
                            static_cast<float>(cy - 22) * 100.0f / H, 68.0f * 100.0f / W,
                            56.0f * 100.0f / H});
      }
    }

    // 3. Bottom Selected Player Detail Card (matches Screenshot 3 bottom-left!)
    const int botY = static_cast<int>(H * 0.748f);
    const int botH = static_cast<int>(H * 0.225f);
    const SDL_Rect detailCard{static_cast<int>(W * 0.180f), botY, static_cast<int>(W * 0.465f),
                              botH};
    pes13::FillRectAlpha(dst, detailCard, 12, 18, 30, 228);
    pes13::DrawRectBorder(dst, detailCard, 1, 76, 124, 184, 220);

    PlayerData* inspectPd = nullptr;
    e_PlayerRole inspectRole = e_PlayerRole_CM;
    if (hoveredSide >= 0 && sidesData[hoveredSide] && hoveredPlayerIdx >= 0 &&
        hoveredPlayerIdx < sidesData[hoveredSide]->GetPlayerNum()) {
      TeamData* htd = sidesData[hoveredSide];
      inspectPd = htd->GetPlayerData(hoveredPlayerIdx);
      inspectRole = (hoveredPlayerIdx < 11)
                        ? htd->GetFormationEntry(hoveredPlayerIdx).role
                        : (inspectPd->GetRoles().empty() ? e_PlayerRole_CM
                                                         : inspectPd->GetRoles().front());
    } else if (teamData && selectedPlayerIdx >= 0 && selectedPlayerIdx < teamData->GetPlayerNum()) {
      inspectPd = teamData->GetPlayerData(selectedPlayerIdx);
      inspectRole = (selectedPlayerIdx < 11)
                        ? teamData->GetFormationEntry(selectedPlayerIdx).role
                        : (inspectPd->GetRoles().empty() ? e_PlayerRole_CM
                                                         : inspectPd->GetRoles().front());
    }

    if (inspectPd) {
      const pes13::PlayerStats4 st = pes13::ComputePlayerStats(inspectPd);
      const std::string fullName =
          inspectPd->GetFirstName().empty()
              ? inspectPd->GetLastName()
              : (inspectPd->GetFirstName() + " " + inspectPd->GetLastName());

      // Top nameplate row: Name | Role pill + OVR + Condition
      pes13::DrawTextUTF8(dst, font, fullName, detailCard.x + 12, detailCard.y + 8,
                          std::max(14, static_cast<int>(botH * 0.16f)), {255, 255, 255, 255},
                          static_cast<int>(detailCard.w * 0.50f), false, true);
      const SDL_Color rc = pes13::RoleBadgeColor(inspectRole);
      const int pillX = detailCard.x + static_cast<int>(detailCard.w * 0.52f);
      pes13::FillRectAlpha(dst, {pillX, detailCard.y + 8, 42, 22}, rc.r, rc.g, rc.b, 240);
      pes13::DrawTextUTF8(dst, font, pes13::TurkishRoleTag(inspectRole), pillX + 21,
                          detailCard.y + 9, 16, {16, 18, 22, 255}, 38, true, false);
      pes13::DrawTextUTF8(dst, font, "OVR " + int_to_str(st.ovr), pillX + 50, detailCard.y + 8, 18,
                          {255, 224, 96, 255}, 86, false, true);
      const SDL_Color cc = pes13::ConditionBadgeColor(inspectPd->GetCondition());
      pes13::DrawTextUTF8(dst, font, pes13::ConditionTextLabel(inspectPd->GetCondition()),
                          pillX + 140, detailCard.y + 10, 14, cc,
                          detailCard.x + detailCard.w - (pillX + 148), false, true);

      // Face portrait
      const int faceSz = std::max(54, botH - 46);
      const SDL_Rect faceRect{detailCard.x + 12, detailCard.y + 38, faceSz, faceSz};
      pes13::FillRectAlpha(dst, faceRect, 24, 34, 52, 235);
      pes13::BlitImage(dst, pes13::GetPlayerFacePortraitPath(inspectPd), faceRect, true, 255);
      pes13::DrawRectBorder(dst, faceRect, 1, 96, 134, 180, 220);

      // Left sub-column: 4 PES 2013 stat bars (TEK, HIZ, FIZ, DAY)
      const char* statNames[4] = {"TEK", "HIZ", "FIZ", "DAY"};
      const int statVals[4] = {st.tek, st.hiz, st.fiz, st.day};
      const int stX = faceRect.x + faceSz + 14;
      const int totalRightW = detailCard.x + detailCard.w - stX - 12;
      const int stW = std::max(140, static_cast<int>(totalRightW * 0.44f));
      const int stRowH = std::max(18, (botH - 60) / 4);
      const int barLeft = stX + 66;
      const int barW = std::max(36, stW - 98);
      for (int i = 0; i < 4; ++i) {
        const int sy = detailCard.y + 36 + i * stRowH;
        const SDL_Color gc = pes13::StatGradeColor(statVals[i]);
        pes13::FillRectAlpha(dst, {stX, sy + 1, 18, stRowH - 3}, gc.r, gc.g, gc.b, 235);
        pes13::DrawTextUTF8(dst, font, pes13::StatLetterGrade(statVals[i]), stX + 9, sy + 1,
                            stRowH - 6, {16, 18, 24, 255}, 16, true, false);
        pes13::DrawTextUTF8(dst, font, statNames[i], stX + 24, sy + 1, stRowH - 4,
                            {238, 244, 252, 255}, 38, false, true);
        pes13::FillRectAlpha(dst, {barLeft, sy + stRowH / 3, barW, stRowH / 3}, 30, 42, 66, 220);
        const int fillW = static_cast<int>(barW * clamp(statVals[i] / 99.0f, 0.0f, 1.0f));
        pes13::FillRectAlpha(dst, {barLeft, sy + stRowH / 3, fillW, stRowH / 3}, gc.r, gc.g, gc.b,
                             240);
        pes13::DrawTextUTF8(dst, font, int_to_str(statVals[i]), barLeft + barW + 4, sy + 1,
                            stRowH - 4, gc, 28, false, true);
      }

      // Right sub-column: PES 2013 Skill Cards (S01-S21) & Playing Style Cards (P01-P18)
      const int cardsX = stX + stW + 10;
      const int cardsW = std::max(80, (detailCard.x + detailCard.w) - cardsX - 10);
      pes13::FillRectAlpha(dst, {cardsX, detailCard.y + 36, cardsW, botH - 62}, 16, 26, 44, 210);
      pes13::DrawRectBorder(dst, {cardsX, detailCard.y + 36, cardsW, botH - 62}, 1, 58, 92, 138, 190);

      const auto sCards = inspectPd->GetSkillCards();
      const auto pCards = inspectPd->GetPlayingStyles();

      auto drawBadgeRow = [&](int rowY, const std::string& header, bool isSkill) {
        pes13::DrawTextUTF8(dst, font, header, cardsX + 6, rowY, 12,
                            isSkill ? SDL_Color{120, 218, 255, 255}
                                    : SDL_Color{255, 206, 84, 255},
                            cardsW - 12, false, true);
        int bx = cardsX + 6;
        const int badgeY = rowY + 15;
        const int count = isSkill ? static_cast<int>(sCards.size()) : static_cast<int>(pCards.size());
        if (count == 0) {
          pes13::DrawTextUTF8(dst, font, TR("pes13_cards_none"), bx, badgeY + 1, 12,
                              {140, 152, 172, 200}, cardsW - 14, false, false);
          return;
        }
        std::string namesSummary;
        for (int idx = 0; idx < count; ++idx) {
          const Pes13CardMeta& meta =
              isSkill ? GetSkillCardMeta(sCards[idx]) : GetPlayingStyleCardMeta(pCards[idx]);
          if (idx > 0)
            namesSummary += ", ";
          std::string fullLocalized = TR(meta.nameLocaleKey);
          // Strip leading "S01 " / "P01 " prefix inside summary so names fit crisply
          if (fullLocalized.size() > 4 && fullLocalized[3] == ' ')
            fullLocalized = fullLocalized.substr(4);
          namesSummary += fullLocalized;
          if (bx + 34 <= cardsX + cardsW - 6) {
            const SDL_Rect pill{bx, badgeY, 32, 16};
            pes13::FillRectAlpha(dst, pill, isSkill ? 28 : 112, isSkill ? 96 : 82,
                                 isSkill ? 148 : 22, 240);
            pes13::DrawRectBorder(dst, pill, 1, isSkill ? 86 : 235, isSkill ? 204 : 185,
                                  isSkill ? 255 : 58, 235);
            pes13::DrawTextUTF8(dst, font, meta.code, pill.x + 16, pill.y + 1, 12,
                                {248, 252, 255, 255}, 30, true, false);
            bx += 35;
          }
        }
        pes13::DrawTextUTF8(dst, font, namesSummary, cardsX + 6, badgeY + 19, 11,
                            {208, 224, 244, 240}, cardsW - 12, false, false);
      };

      drawBadgeRow(detailCard.y + 39, TR("pes13_skill_cards"), true);
      const int rowSplit = detailCard.y + 39 + std::max(44, (botH - 68) / 2);
      drawBadgeRow(rowSplit, TR("pes13_style_cards"), false);

      // Swap guidance & recent swap confirmation footer
      const unsigned long nowMs = EnvironmentManager::GetInstance().GetTime_ms();
      const bool hasRecentSwap = (!lastSwapMessage.empty() && nowMs < lastSwapTime_ms + 3200);
      const std::string swapText =
          (swapArmedTeam == teamID && swapArmedIdx >= 0 && swapArmedIdx < teamData->GetPlayerNum())
              ? TRF("pes13_swap_active", {teamData->GetPlayerData(swapArmedIdx)->GetLastName()})
              : (hasRecentSwap ? lastSwapMessage : TR("pes13_swap_hint"));
      const SDL_Color swapCol =
          (swapArmedIdx >= 0) ? SDL_Color{255, 214, 70, 255}
                              : (hasRecentSwap ? SDL_Color{110, 255, 160, 255}
                                               : SDL_Color{156, 204, 242, 225});
      pes13::DrawTextUTF8(dst, font, swapText, stX, detailCard.y + botH - 22, 13, swapCol,
                          totalRightW, false, true);
    }

    // 4. Bottom-Right Action Controls (2x2 clean bevel buttons)
    const std::string actionLabels[4] = {
        TR("gameplan_formation") + ": " + ComputeFormationLabel(teamData),
        TR("gameplan_tactics"),
        TR("pes13_switch_team"),
        TR("action_back"),
    };
    for (int i = 0; i < 4; ++i) {
      float ax, ay, aw, ah;
      GetActionButtonRect(i, ax, ay, aw, ah);
      const SDL_Rect ar{static_cast<int>(W * ax * 0.01f), static_cast<int>(H * ay * 0.01f),
                        static_cast<int>(W * aw * 0.01f), static_cast<int>(H * ah * 0.01f)};
      const bool disabled = (i == 2 && inLiveMatch);
      const bool hov = (hoveredAction == i && !disabled);
      const bool highlight = (i == 1 && tacticsOpen);
      pes13::DrawBevelPill(
          dst, ar,
          disabled ? SDL_Color{28, 32, 42, 160}
                   : ((hov || highlight) ? SDL_Color{28, 122, 214, 240}
                                         : SDL_Color{34, 52, 82, 232}),
          {14, 22, 38, 240},
          (hov || highlight) ? SDL_Color{255, 210, 48, 255} : SDL_Color{0, 185, 240, 215},
          hov ? 2 : 1);
      pes13::DrawTextUTF8(dst, font, actionLabels[i], ar.x + ar.w / 2,
                          ar.y + static_cast<int>(ar.h * 0.25f),
                          std::max(12, static_cast<int>(ar.h * 0.45f)),
                          disabled ? SDL_Color{130, 140, 158, 180} : SDL_Color{245, 250, 255, 255},
                          ar.w - 14, true, true);
    }

    // 5. Optional Tactics Overlay Drawer
    if (tacticsOpen && !tacticsItems.empty()) {
      const SDL_Rect pan{static_cast<int>(W * 0.22f), static_cast<int>(H * 0.14f),
                         static_cast<int>(W * 0.56f), static_cast<int>(H * 0.58f)};
      pes13::DrawBevelPill(dst, pan, {18, 34, 62, 248}, {8, 16, 30, 252},
                           {0, 200, 255, 250}, 2);
      pes13::DrawTextUTF8(dst, font, TR("gameplan_tactics"), pan.x + pan.w / 2, pan.y + 8, 20,
                          {0, 215, 255, 255}, pan.w - 30, true, true);
      const int maxVis = std::min(9, static_cast<int>(tacticsItems.size()));
      const int scrollOff = std::clamp(tacticsRow - 4, 0,
                                       std::max(0, static_cast<int>(tacticsItems.size()) - maxVis));
      const int rh = std::max(24, (pan.h - 52) / maxVis);
      for (int vis = 0; vis < maxVis; ++vis) {
        const int idx = scrollOff + vis;
        const auto& item = tacticsItems[idx];
        const SDL_Rect rr{pan.x + 12, pan.y + 38 + vis * rh, pan.w - 24, rh - 4};
        const bool active = (idx == tacticsRow);
        pes13::DrawBevelPill(dst, rr,
                             active ? SDL_Color{24, 108, 198, 242} : SDL_Color{26, 32, 46, 225},
                             {14, 20, 34, 238},
                             active ? SDL_Color{255, 210, 48, 255} : SDL_Color{76, 92, 120, 200}, 1);
        pes13::DrawTextUTF8(dst, font, item.label, rr.x + 10, rr.y + 5, std::max(11, rh - 14),
                            {236, 244, 255, 255}, static_cast<int>(rr.w * 0.54f), false, true);
        const int barX = rr.x + static_cast<int>(rr.w * 0.58f);
        const int barW = rr.w - static_cast<int>(rr.w * 0.62f) - 48;
        pes13::FillRectAlpha(dst, {barX, rr.y + rr.h / 3, barW, rr.h / 3}, 16, 24, 38, 230);
        pes13::FillRectAlpha(dst,
                             {barX, rr.y + rr.h / 3, static_cast<int>(barW * item.value), rr.h / 3},
                             0, 208, 255, 245);
        pes13::DrawTextUTF8(dst, font, int_to_str(static_cast<int>(std::lround(item.value * 100))),
                            barX + barW + 10, rr.y + 5, std::max(11, rh - 14),
                            {255, 226, 110, 255}, 38, false, true);
      }
    }
  });
}

void GamePlanPage::Process() {
  Gui2Page::Process();

  const pes13::MouseState mouse = pes13::PollMouse(windowManager, prevMouseDown);

  if (tacticsOpen && mouse.clicked) {
    if (pes13::HitRect(mouse, 22.0f, 14.0f, 56.0f, 58.0f) && !tacticsItems.empty()) {
      const int maxVis = std::min(9, static_cast<int>(tacticsItems.size()));
      const int scrollOff = std::clamp(tacticsRow - 4, 0,
                                       std::max(0, static_cast<int>(tacticsItems.size()) - maxVis));
      const int vis = std::clamp(static_cast<int>((mouse.y - 19.0f) / (50.0f / maxVis)), 0, maxVis - 1);
      tacticsRow = scrollOff + vis;
      tacticsItems[tacticsRow].value =
          clamp(tacticsItems[tacticsRow].value + (mouse.x < 64.0f ? -0.1f : 0.1f), 0.0f, 1.0f);
      CommitTacticsToTeam();
      windowManager->PlayHoverSound();
      needsRedraw = true;
      return;
    }
    tacticsOpen = false;
    CommitTacticsToTeam();
    needsRedraw = true;
    return;
  }

  int nowHoverSide = -1;
  int nowHoverPlayer = -1;
  for (const auto& hn : hitNodes) {
    if (pes13::HitRect(mouse, hn.x, hn.y, hn.w, hn.h)) {
      nowHoverSide = hn.teamSlot;
      nowHoverPlayer = hn.playerIdx;
      break;
    }
  }

  int nowHoverAction = -1;
  for (int i = 0; i < 4; ++i) {
    float ax, ay, aw, ah;
    GetActionButtonRect(i, ax, ay, aw, ah);
    if (pes13::HitRect(mouse, ax, ay, aw, ah)) {
      nowHoverAction = i;
      break;
    }
  }

  if (nowHoverSide != hoveredSide || nowHoverPlayer != hoveredPlayerIdx ||
      nowHoverAction != hoveredAction) {
    hoveredSide = nowHoverSide;
    hoveredPlayerIdx = nowHoverPlayer;
    hoveredAction = nowHoverAction;
    if (hoveredPlayerIdx >= 0 || hoveredAction >= 0)
      windowManager->PlayHoverSound();
    needsRedraw = true;
  }

  if (mouse.clicked) {
    if (!inLiveMatch && pes13::HitRect(mouse, 44.5f, 1.8f, 11.0f, 6.4f)) {
      SwitchEditingTeam(1 - teamID);
      return;
    }
    if (nowHoverPlayer >= 0) {
      ActivatePlayerSelection(nowHoverSide, nowHoverPlayer);
      return;
    }
    if (nowHoverAction >= 0) {
      PerformAction(nowHoverAction);
      return;
    }
  }

  if (needsRedraw) {
    RenderCanvas();
  }
}

void GamePlanPage::ProcessKeyboardEvent(KeyboardEvent* event) {
  if (event->GetKeyOnce(SDLK_f)) {
    PerformAction(0);
    event->Accept();
    return;
  }
  if (event->GetKeyOnce(SDLK_t)) {
    PerformAction(1);
    event->Accept();
    return;
  }
  if (event->GetKeyOnce(SDLK_TAB)) {
    if (!inLiveMatch)
      SwitchEditingTeam(1 - teamID);
    event->Accept();
    return;
  }
  event->Ignore();
}

void GamePlanPage::ProcessWindowingEvent(WindowingEvent* event) {
  const Vector3 dir = event->GetDirection();
  if (tacticsOpen) {
    const int n = static_cast<int>(tacticsItems.size());
    if (n > 0 && fabs(dir.coords[1]) > 0.5f) {
      const int d = (dir.coords[1] > 0.5f) ? 1 : -1;
      tacticsRow = ((tacticsRow + d) % n + n) % n;
      windowManager->PlayHoverSound();
      needsRedraw = true;
      event->Accept();
      return;
    }
    if (n > 0 && fabs(dir.coords[0]) > 0.5f) {
      tacticsItems[tacticsRow].value =
          clamp(tacticsItems[tacticsRow].value + (dir.coords[0] > 0.5f ? 0.1f : -0.1f), 0.0f,
                1.0f);
      CommitTacticsToTeam();
      windowManager->PlayHoverSound();
      needsRedraw = true;
      event->Accept();
      return;
    }
    if (event->IsActivate() || event->IsEscape()) {
      tacticsOpen = false;
      CommitTacticsToTeam();
      windowManager->PlayClickSound();
      needsRedraw = true;
      event->Accept();
      return;
    }
    event->Ignore();
    return;
  }

  const int totalP = teamData ? std::min(23, teamData->GetPlayerNum()) : 11;
  if (fabs(dir.coords[1]) > 0.5f || fabs(dir.coords[0]) > 0.5f) {
    const int d = (dir.coords[1] > 0.5f || dir.coords[0] > 0.5f) ? 1 : -1;
    selectedPlayerIdx = ((selectedPlayerIdx + d) % totalP + totalP) % totalP;
    windowManager->PlayHoverSound();
    needsRedraw = true;
    event->Accept();
    return;
  }
  if (event->IsActivate()) {
    ActivatePlayerSelection(teamID, selectedPlayerIdx);
    event->Accept();
    return;
  }
  if (event->IsEscape()) {
    if (swapArmedIdx >= 0) {
      swapArmedTeam = -1;
      swapArmedIdx = -1;
      windowManager->PlayClickSound();
      needsRedraw = true;
    } else {
      CommitTacticsToTeam();
      GoBack();
    }
    event->Accept();
    return;
  }
  event->Ignore();
}
