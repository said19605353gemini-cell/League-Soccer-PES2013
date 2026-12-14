#include "commentary.hpp"

#include <algorithm>
#include <filesystem>

#include "../main.hpp"
#include "data/teamdata.hpp"
#include "managers/resourcemanagerpool.hpp"
#include "scene/objectfactory.hpp"
#include "scene/resources/soundbuffer.hpp"

namespace {

std::string LowerAscii(std::string s) {
  std::transform(s.begin(), s.end(), s.begin(), [](unsigned char c) {
    return static_cast<char>(std::tolower(c));
  });
  return s;
}

bool ContainsAny(const std::string& hay, std::initializer_list<const char*> needles) {
  for (const char* n : needles) {
    if (hay.find(n) != std::string::npos)
      return true;
  }
  return false;
}

bool IsHighPriority(CommentaryEvent ev) {
  switch (ev) {
    case CommentaryEvent::Goal:
    case CommentaryEvent::OwnGoal:
    case CommentaryEvent::RedCard:
    case CommentaryEvent::HalfTime:
    case CommentaryEvent::FullTime:
    case CommentaryEvent::Kickoff:
    case CommentaryEvent::SecondHalf:
      return true;
    default:
      return false;
  }
}

unsigned long CooldownFor(CommentaryEvent ev) {
  switch (ev) {
    case CommentaryEvent::Goal:
    case CommentaryEvent::OwnGoal:
    case CommentaryEvent::Kickoff:
    case CommentaryEvent::HalfTime:
    case CommentaryEvent::SecondHalf:
    case CommentaryEvent::FullTime:
      return 2800;
    case CommentaryEvent::Save:
    case CommentaryEvent::CloseMiss:
      return 3000;
    case CommentaryEvent::GoodShot:
    case CommentaryEvent::Shot:
    case CommentaryEvent::Post:
      return 3200;
    case CommentaryEvent::RedCard:
    case CommentaryEvent::YellowCard:
    case CommentaryEvent::Corner:
    case CommentaryEvent::Foul:
    case CommentaryEvent::Offside:
      return 4500;
    case CommentaryEvent::GoodPass:
    case CommentaryEvent::Cross:
      return 5500;
    case CommentaryEvent::Tackle:
      return 6500;
    case CommentaryEvent::Attack:
      return 7500;
    case CommentaryEvent::Ambient:
      return 13500;
    default:
      return 5000;
  }
}

}  // namespace

MatchCommentary::~MatchCommentary() {
  Exit();
}

void MatchCommentary::Init(const std::shared_ptr<Scene3D>& scene, bool isFenerbahceMatch,
                           TeamData* homeTeam, TeamData* awayTeam) {
  Exit();
  scene3D = scene;
  lastPlayed_ms.fill(0);
  lastPlayerCall_ms = 0;
  lastCalledPlayerId = -1;
  busyUntil_ms = 0;

  std::string cfgLang = LowerAscii(GetConfiguration()->Get("audio_commentary_lang", "auto"));
  if (cfgLang == "off" || cfgLang == "none" || cfgLang == "0") {
    activeLang = "off";
    return;
  }
  if (cfgLang == "tr" || cfgLang == "en") {
    activeLang = cfgLang;
  } else {
    const std::string uiLang = LowerAscii(GetConfiguration()->Get("locale_language", "tr"));
    activeLang = (uiLang == "tr") ? "tr" : "en";
  }

  if (isFenerbahceMatch && activeLang == "tr") {
    LoadClips(CommentaryEvent::Kickoff, {"fb_kickoff_01", "kickoff_01", "kickoff_02"});
    LoadClips(CommentaryEvent::Goal, {"fb_goal_01", "fb_goal_02", "goal_01", "goal_02"});
    LoadClips(CommentaryEvent::Attack, {"fb_attack_01", "fb_attack_02", "attack_01", "attack_02"});
    LoadClips(CommentaryEvent::Ambient,
              {"fb_ambient_01", "fb_ambient_02", "fb_ambient_03", "ambient_01", "ambient_02",
               "ambient_03", "ambient_04", "ambient_05", "ambient_06"});
  } else {
    LoadClips(CommentaryEvent::Kickoff, {"kickoff_01", "kickoff_02"});
    LoadClips(CommentaryEvent::Goal, {"goal_01", "goal_02", "goal_03"});
    LoadClips(CommentaryEvent::Attack, {"attack_01", "attack_02"});
    LoadClips(CommentaryEvent::Ambient,
              {"ambient_01", "ambient_02", "ambient_03", "ambient_04", "ambient_05", "ambient_06"});
  }

  LoadClips(CommentaryEvent::OwnGoal, {"own_goal_01"});
  LoadClips(CommentaryEvent::Shot, {"shot_01", "shot_02"});
  LoadClips(CommentaryEvent::GoodShot,
            {"good_shot_01", "good_shot_02", "good_shot_03", "good_shot_04", "good_shot_05"});
  LoadClips(CommentaryEvent::CloseMiss, {"close_miss_01", "close_miss_02", "close_miss_03"});
  LoadClips(CommentaryEvent::GoodPass,
            {"good_pass_01", "good_pass_02", "good_pass_03", "good_pass_04"});
  LoadClips(CommentaryEvent::Cross, {"cross_01", "cross_02", "cross_03"});
  LoadClips(CommentaryEvent::Save, {"save_01", "save_02", "save_03"});
  LoadClips(CommentaryEvent::Post, {"post_01", "post_02"});
  LoadClips(CommentaryEvent::Tackle, {"tackle_01"});
  LoadClips(CommentaryEvent::Foul, {"foul_01"});
  LoadClips(CommentaryEvent::YellowCard, {"yellow_card_01"});
  LoadClips(CommentaryEvent::RedCard, {"red_card_01"});
  LoadClips(CommentaryEvent::Corner, {"corner_01"});
  LoadClips(CommentaryEvent::Offside, {"offside_01"});
  LoadClips(CommentaryEvent::HalfTime, {"halftime_01"});
  LoadClips(CommentaryEvent::SecondHalf, {"secondhalf_01"});
  LoadClips(CommentaryEvent::FullTime, {"fulltime_01"});

  LoadPlayerClips(homeTeam);
  LoadPlayerClips(awayTeam);
}

void MatchCommentary::Exit() {
  if (scene3D) {
    for (auto& bucket : clips) {
      for (auto& clip : bucket) {
        if (clip.sound)
          scene3D->DeleteObject(clip.sound);
      }
      bucket.clear();
    }
    for (auto& kv : playerNameClips) {
      if (kv.second.sound)
        scene3D->DeleteObject(kv.second.sound);
    }
    for (auto& kv : playerGoalClips) {
      if (kv.second.sound)
        scene3D->DeleteObject(kv.second.sound);
    }
  } else {
    for (auto& bucket : clips) {
      bucket.clear();
    }
  }
  playerNameClips.clear();
  playerGoalClips.clear();
  scene3D.reset();
}

bool MatchCommentary::LoadSingleFile(const std::string& relPath, const std::string& objName,
                                     Clip& outClip) {
  if (!std::filesystem::exists(relPath))
    return false;

  boost::intrusive_ptr<Resource<SoundBuffer>> buffer =
      ResourceManagerPool::GetInstance()
          .GetManager<SoundBuffer>(e_ResourceType_SoundBuffer)
          ->Fetch(relPath, true, true);
  if (!buffer || !buffer->GetResource() || !buffer->GetResource()->GetData())
    return false;

  const WavData* wav = buffer->GetResource()->GetData();
  const unsigned int bytesPerSec =
      std::max(1u, wav->frequency * std::max(1, wav->channels) * std::max(1, wav->bits / 8));
  outClip.duration_ms = std::max(
      700UL,
      static_cast<unsigned long>((static_cast<unsigned long long>(wav->size) * 1000ULL) / bytesPerSec));

  outClip.sound = boost::static_pointer_cast<Sound>(
      ObjectFactory::GetInstance().CreateObject(objName, e_ObjectType_Sound));
  scene3D->CreateSystemObjects(outClip.sound);
  outClip.sound->SetSoundBuffer(buffer);
  outClip.sound->SetRadius(5000.0f);
  outClip.sound->SetGain(0.0f);
  outClip.sound->SetLoop(false);
  scene3D->AddObject(outClip.sound);
  return true;
}

void MatchCommentary::LoadClips(CommentaryEvent event, const std::vector<std::string>& names) {
  auto& bucket = clips[static_cast<size_t>(event)];
  for (const auto& name : names) {
    const std::string relPath = "media/sounds/commentary/" + activeLang + "/" + name + ".wav";
    Clip c;
    if (LoadSingleFile(relPath, "commentary_" + activeLang + "_" + name, c)) {
      bucket.push_back(c);
    }
  }
}

void MatchCommentary::LoadPlayerClips(TeamData* team) {
  if (!team || activeLang == "off")
    return;
  const auto& players = team->GetPlayerData();
  for (const auto& p : players) {
    if (!p)
      continue;
    const int pid = p->GetDatabaseID();
    if (pid <= 0)
      continue;
    const std::string idStr = std::to_string(pid);
    if (playerNameClips.find(pid) == playerNameClips.end()) {
      Clip c;
      if (LoadSingleFile("media/sounds/commentary/" + activeLang + "/players/p_" + idStr + ".wav",
                         "commentary_player_" + idStr, c)) {
        playerNameClips.emplace(pid, c);
      }
    }
    if (playerGoalClips.find(pid) == playerGoalClips.end()) {
      Clip c;
      if (LoadSingleFile("media/sounds/commentary/" + activeLang + "/players_goal/p_" + idStr +
                             "_goal.wav",
                         "commentary_player_goal_" + idStr, c)) {
        playerGoalClips.emplace(pid, c);
      }
    }
  }
}

void MatchCommentary::Trigger(CommentaryEvent event, unsigned long now_ms, const Vector3& listenerPos) {
  if (activeLang == "off" || !scene3D)
    return;

  const size_t idx = static_cast<size_t>(event);
  const auto& bucket = clips[idx];
  if (bucket.empty())
    return;

  const float masterVol = clamp(GetConfiguration()->GetReal("audio_volume", 0.5f), 0.0f, 1.0f);
  const float commVol = clamp(GetConfiguration()->GetReal("audio_commentary_volume", 1.0f), 0.0f, 2.0f);
  if (masterVol <= 0.001f || commVol <= 0.001f)
    return;

  const unsigned long cooldown = CooldownFor(event);
  if (lastPlayed_ms[idx] != 0 && now_ms < lastPlayed_ms[idx] + cooldown)
    return;

  if (!IsHighPriority(event) && now_ms < busyUntil_ms + 350)
    return;

  if (IsHighPriority(event) && now_ms < busyUntil_ms && event != CommentaryEvent::Goal &&
      event != CommentaryEvent::OwnGoal && event != CommentaryEvent::FullTime) {
    if (now_ms + 1200 < busyUntil_ms)
      return;
  }

  const int pickIdx = static_cast<int>(random(0.0f, static_cast<float>(bucket.size()) - 0.01f));
  const size_t pick =
      static_cast<size_t>(std::max(0, std::min(pickIdx, static_cast<int>(bucket.size()) - 1)));
  const Clip& clip = bucket[pick];
  if (!clip.sound)
    return;

  const float gainBoost = (event == CommentaryEvent::Goal || event == CommentaryEvent::OwnGoal)
                              ? 2.45f
                              : 2.20f;
  const float gainMax = (event == CommentaryEvent::Goal || event == CommentaryEvent::OwnGoal)
                            ? 2.50f
                            : 2.30f;
  clip.sound->SetPosition(listenerPos);
  clip.sound->SetGain(clamp(masterVol * commVol * gainBoost, 0.0f, gainMax));
  clip.sound->Poke(e_SystemType_Audio);

  lastPlayed_ms[idx] = now_ms;
  busyUntil_ms = now_ms + clip.duration_ms;
}

bool MatchCommentary::TriggerPlayer(int playerDatabaseID, bool isGoal, unsigned long now_ms,
                                    const Vector3& listenerPos) {
  if (activeLang == "off" || !scene3D || playerDatabaseID <= 0)
    return false;

  const float masterVol = clamp(GetConfiguration()->GetReal("audio_volume", 0.5f), 0.0f, 1.0f);
  const float commVol = clamp(GetConfiguration()->GetReal("audio_commentary_volume", 1.0f), 0.0f, 2.0f);
  if (masterVol <= 0.001f || commVol <= 0.001f)
    return false;

  if (isGoal) {
    auto it = playerGoalClips.find(playerDatabaseID);
    if (it == playerGoalClips.end() || !it->second.sound)
      return false;
    it->second.sound->SetPosition(listenerPos);
    it->second.sound->SetGain(clamp(masterVol * commVol * 2.45f, 0.0f, 2.50f));
    it->second.sound->Poke(e_SystemType_Audio);
    busyUntil_ms = now_ms + it->second.duration_ms;
    lastPlayerCall_ms = now_ms;
    lastCalledPlayerId = playerDatabaseID;
    return true;
  }

  // Non-goal live player name callouts: spaced naturally every ~3.6s and avoiding immediate repeat.
  if (now_ms < busyUntil_ms + 350)
    return false;
  if (lastPlayerCall_ms != 0 && now_ms < lastPlayerCall_ms + 3600)
    return false;
  if (playerDatabaseID == lastCalledPlayerId && now_ms < lastPlayerCall_ms + 9000)
    return false;

  auto it = playerNameClips.find(playerDatabaseID);
  if (it == playerNameClips.end() || !it->second.sound)
    return false;

  it->second.sound->SetPosition(listenerPos);
  it->second.sound->SetGain(clamp(masterVol * commVol * 2.10f, 0.0f, 2.20f));
  it->second.sound->Poke(e_SystemType_Audio);
  busyUntil_ms = now_ms + it->second.duration_ms;
  lastPlayerCall_ms = now_ms;
  lastCalledPlayerId = playerDatabaseID;
  return true;
}

std::vector<std::string> MatchCommentary::ChantPathsForMatch(const TeamData* homeTeam,
                                                                 const TeamData* awayTeam) {
  auto chantsForTeam = [](const TeamData* td) -> std::vector<std::string> {
    if (!td)
      return {};
    const std::string n = LowerAscii(td->GetName() + " " + td->GetShortName());
    if (ContainsAny(n, {"fenerbah", "fb"}))
      return {"media/sounds/chants/fb_chant_1.wav", "media/sounds/chants/fb_chant_2.wav",
              "media/sounds/chants/fb_chant_3.wav"};
    if (ContainsAny(n, {"galatasaray", "gs"}))
      return {"media/sounds/chants/gs_chant_1.wav", "media/sounds/chants/gs_chant_2.wav",
              "media/sounds/chants/gs_chant_3.wav"};
    if (ContainsAny(n, {"besiktas", "beşiktaş", "bjk"}))
      return {"media/sounds/chants/bjk_chant_1.wav", "media/sounds/chants/bjk_chant_2.wav",
              "media/sounds/chants/bjk_chant_3.wav"};
    if (ContainsAny(n, {"trabzon", "ts"}))
      return {"media/sounds/chants/ts_chant_1.wav", "media/sounds/chants/ts_chant_2.wav",
              "media/sounds/chants/ts_chant_3.wav"};
    return {};
  };

  std::vector<std::string> chosen = chantsForTeam(homeTeam);
  if (chosen.empty())
    chosen = chantsForTeam(awayTeam);
  if (!chosen.empty() && std::filesystem::exists(chosen[0]))
    return chosen;
  return {"media/sounds/chants/chant_drums.wav", "media/sounds/chants/chant_ole.wav",
          "media/sounds/chants/chant_anthem.wav"};
}

bool MatchCommentary::IsFenerbahceTeam(const TeamData* teamData) {
  if (!teamData)
    return false;
  const std::string name = LowerAscii(teamData->GetName() + " " + teamData->GetShortName());
  return ContainsAny(name, {"fenerbah", "fb"});
}

std::string MatchCommentary::GoalMusicPathForTeam(const TeamData* teamData) {
  if (!teamData)
    return "media/sounds/goal_music/goal_default.wav";

  const std::string name = LowerAscii(teamData->GetName() + " " + teamData->GetShortName());
  if (ContainsAny(name, {"fenerbah", "fb"}))
    return "media/sounds/goal_music/goal_fenerbahce.wav";
  if (ContainsAny(name, {"galatasaray", "gs"}))
    return "media/sounds/goal_music/goal_galatasaray.wav";
  if (ContainsAny(name, {"besiktas", "beşiktaş", "bjk"}))
    return "media/sounds/goal_music/goal_besiktas.wav";
  if (ContainsAny(name, {"trabzon"}))
    return "media/sounds/goal_music/goal_trabzonspor.wav";
  if (ContainsAny(name, {"madrid", "barcelona", "atletico", "sevilla", "milan", "inter", "juve", "psg"}))
    return "media/sounds/goal_music/goal_madrid_barca.wav";
  if (ContainsAny(name, {"bayern", "dortmund", "leverkusen", "leipzig"}))
    return "media/sounds/goal_music/goal_bayern_dortmund.wav";
  if (ContainsAny(name, {"liverpool", "arsenal", "chelsea", "city", "united", "tottenham"}))
    return "media/sounds/goal_music/goal_premier.wav";
  return "media/sounds/goal_music/goal_default.wav";
}
