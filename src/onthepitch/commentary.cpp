#include "commentary.hpp"

#include <algorithm>
#include <filesystem>

#include "../main.hpp"
#include "data/teamdata.hpp"
#include "managers/resourcemanagerpool.hpp"
#include "scene/objectfactory.hpp"
#include "scene/resources/soundbuffer.hpp"
#include "systems/audio/web_audio_lazy.hpp"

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
    case CommentaryEvent::EqualizerGoal:
    case CommentaryEvent::GoAheadGoal:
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

bool IsAnalystEvent(CommentaryEvent ev) {
  return ev == CommentaryEvent::AnalystGoal || ev == CommentaryEvent::AnalystSave ||
         ev == CommentaryEvent::AnalystPost || ev == CommentaryEvent::AnalystCloseMiss ||
         ev == CommentaryEvent::AnalystCard || ev == CommentaryEvent::AnalystCounter ||
         ev == CommentaryEvent::AnalystLateDrama || ev == CommentaryEvent::AnalystBanter;
}

std::string ResolveAudioAssetPath(const std::string& stemNoExt) {
  if (std::filesystem::exists(stemNoExt + ".mp3"))
    return stemNoExt + ".mp3";
  if (std::filesystem::exists(stemNoExt + ".wav"))
    return stemNoExt + ".wav";
  return stemNoExt + ".mp3";
}

unsigned long CooldownFor(CommentaryEvent ev) {
  switch (ev) {
    case CommentaryEvent::Goal:
    case CommentaryEvent::OwnGoal:
    case CommentaryEvent::EqualizerGoal:
    case CommentaryEvent::GoAheadGoal:
    case CommentaryEvent::Kickoff:
    case CommentaryEvent::HalfTime:
    case CommentaryEvent::SecondHalf:
    case CommentaryEvent::FullTime:
      return 2800;
    case CommentaryEvent::Save:
    case CommentaryEvent::CloseMiss:
    case CommentaryEvent::LongRangeShot:
      return 2900;
    case CommentaryEvent::GoodShot:
    case CommentaryEvent::Shot:
    case CommentaryEvent::Post:
      return 3100;
    case CommentaryEvent::CounterAttack:
    case CommentaryEvent::PenaltyBoxDanger:
      return 5200;
    case CommentaryEvent::RedCard:
    case CommentaryEvent::YellowCard:
    case CommentaryEvent::Corner:
    case CommentaryEvent::Foul:
    case CommentaryEvent::FreeKick:
    case CommentaryEvent::Offside:
      return 4200;
    case CommentaryEvent::GoodPass:
    case CommentaryEvent::Cross:
      return 5500;
    case CommentaryEvent::Tackle:
      return 5800;
    case CommentaryEvent::Attack:
      return 7000;
    case CommentaryEvent::LateDrama:
    case CommentaryEvent::DominantLead:
    case CommentaryEvent::MidfieldBattle:
    case CommentaryEvent::Ambient:
      return 11500;
    case CommentaryEvent::AnalystGoal:
    case CommentaryEvent::AnalystSave:
    case CommentaryEvent::AnalystPost:
    case CommentaryEvent::AnalystCloseMiss:
    case CommentaryEvent::AnalystCard:
    case CommentaryEvent::AnalystCounter:
    case CommentaryEvent::AnalystLateDrama:
    case CommentaryEvent::AnalystBanter:
      return 3400;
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
  (void)isFenerbahceMatch;
  Exit();
  scene3D = scene;
  lastPlayed_ms.fill(0);
  lastPlayerCall_ms = 0;
  lastCalledPlayerId = -1;
  busyUntil_ms = 0;
  pendingFollowUpEvent = CommentaryEvent::Count;
  pendingFollowUpTime_ms = 0;

  const std::string cfgLang = LowerAscii(GetConfiguration()->Get("audio_commentary_lang", "en"));
  if (cfgLang == "off" || cfgLang == "none" || cfgLang == "0") {
    activeLang = "off";
    return;
  }
  // English-only commentary (Turkish commentary disabled).
  activeLang = "en";
  cachedHomeTeam = homeTeam;
  cachedAwayTeam = awayTeam;
  queuedEventClips.clear();
  loadedPlayerNameIds.clear();
  loadedPlayerGoalIds.clear();
  lastWebAudioGen = GetWebAudioReadyGeneration();
  lastLazyPoll_ms = 0;

  LoadClips(CommentaryEvent::Kickoff, {"kickoff_01", "kickoff_02", "kickoff_03"});
  LoadClips(CommentaryEvent::Goal, {"goal_01", "goal_02", "goal_03", "goal_04"});
  LoadClips(CommentaryEvent::EqualizerGoal, {"equalizer_01", "equalizer_02", "goal_01", "goal_02"});
  LoadClips(CommentaryEvent::GoAheadGoal, {"go_ahead_01", "go_ahead_02", "goal_01", "goal_03"});
  LoadClips(CommentaryEvent::Attack, {"attack_01", "attack_02"});
  LoadClips(CommentaryEvent::CounterAttack, {"counter_01", "counter_02"});
  LoadClips(CommentaryEvent::PenaltyBoxDanger, {"danger_box_01", "danger_box_02", "attack_01"});
  LoadClips(CommentaryEvent::Ambient, {"ambient_01", "ambient_02", "ambient_03"});

  LoadClips(CommentaryEvent::OwnGoal, {"own_goal_01"});
  LoadClips(CommentaryEvent::Shot, {"shot_01", "shot_02", "shot_03"});
  LoadClips(CommentaryEvent::GoodShot,
            {"good_shot_01", "good_shot_02", "good_shot_03", "good_shot_04"});
  LoadClips(CommentaryEvent::LongRangeShot, {"long_shot_01", "long_shot_02", "good_shot_04"});
  LoadClips(CommentaryEvent::CloseMiss, {"close_miss_01", "close_miss_02", "close_miss_03"});
  LoadClips(CommentaryEvent::GoodPass, {"good_pass_01", "good_pass_02"});
  LoadClips(CommentaryEvent::Cross, {"cross_01", "cross_02"});
  LoadClips(CommentaryEvent::Save, {"save_01", "save_02", "save_03", "save_04"});
  LoadClips(CommentaryEvent::Post, {"post_01", "post_02"});
  LoadClips(CommentaryEvent::Tackle, {"tackle_01", "tackle_02"});
  LoadClips(CommentaryEvent::Foul, {"foul_01"});
  LoadClips(CommentaryEvent::FreeKick, {"freekick_01", "freekick_02", "foul_01"});
  LoadClips(CommentaryEvent::YellowCard, {"yellow_card_01"});
  LoadClips(CommentaryEvent::RedCard, {"red_card_01"});
  LoadClips(CommentaryEvent::Corner, {"corner_01"});
  LoadClips(CommentaryEvent::Offside, {"offside_01"});
  LoadClips(CommentaryEvent::HalfTime, {"halftime_01"});
  LoadClips(CommentaryEvent::SecondHalf, {"secondhalf_01"});
  LoadClips(CommentaryEvent::FullTime, {"fulltime_01"});
  LoadClips(CommentaryEvent::LateDrama, {"late_drama_01"});
  LoadClips(CommentaryEvent::DominantLead, {"dominant_01"});
  LoadClips(CommentaryEvent::MidfieldBattle, {"midfield_01", "ambient_01"});

  // Co-commentator (Analyst) & duo banter follow-up reactions
  LoadClips(CommentaryEvent::AnalystGoal, {"analyst_goal_01", "analyst_goal_02", "analyst_goal_03"});
  LoadClips(CommentaryEvent::AnalystSave, {"analyst_save_01", "analyst_save_02"});
  LoadClips(CommentaryEvent::AnalystPost, {"analyst_post_01"});
  LoadClips(CommentaryEvent::AnalystCloseMiss, {"analyst_miss_01"});
  LoadClips(CommentaryEvent::AnalystCard, {"analyst_card_01"});
  LoadClips(CommentaryEvent::AnalystCounter, {"analyst_counter_01"});
  LoadClips(CommentaryEvent::AnalystLateDrama, {"analyst_late_01"});
  LoadClips(CommentaryEvent::AnalystBanter, {"analyst_banter_01", "analyst_banter_02"});

  auto loadFeaturedClubClips = [&](TeamData* td) {
    if (!td)
      return;
    const std::string n = LowerAscii(td->GetName() + " " + td->GetShortName());
    std::string prefix;
    if (ContainsAny(n, {"fenerbah", "fb"}))
      prefix = "club_fb_";
    else if (ContainsAny(n, {"real madrid"}))
      prefix = "club_rm_";
    else if (ContainsAny(n, {"barcel"}))
      prefix = "club_barca_";
    else if (ContainsAny(n, {"galatasaray", "gs"}))
      prefix = "club_gs_";
    if (prefix.empty())
      return;
    LoadClips(CommentaryEvent::Kickoff, {prefix + "kickoff"});
    LoadClips(CommentaryEvent::Goal, {prefix + "goal_01", prefix + "goal_02"});
    LoadClips(CommentaryEvent::GoAheadGoal, {prefix + "goal_01"});
    LoadClips(CommentaryEvent::Attack, {prefix + "attack"});
    LoadClips(CommentaryEvent::Ambient, {prefix + "ambient"});
  };
  loadFeaturedClubClips(homeTeam);
  loadFeaturedClubClips(awayTeam);

  LoadPlayerClips(homeTeam);
  LoadPlayerClips(awayTeam);

#ifdef __EMSCRIPTEN__
  std::vector<std::string> prefetch;
  prefetch.reserve(queuedEventClips.size() + 80);
  for (const auto& item : queuedEventClips) {
    prefetch.push_back("media/sounds/commentary/" + activeLang + "/" + item.second + ".mp3");
  }
  auto addTeamPlayerPaths = [&](TeamData* td) {
    if (!td)
      return;
    for (const auto& p : td->GetPlayerData()) {
      if (!p || p->GetDatabaseID() <= 0)
        continue;
      const std::string idStr = std::to_string(p->GetDatabaseID());
      prefetch.push_back("media/sounds/commentary/" + activeLang + "/players/p_" + idStr + ".mp3");
      prefetch.push_back("media/sounds/commentary/" + activeLang + "/players_goal/p_" + idStr +
                         "_goal.mp3");
    }
  };
  addTeamPlayerPaths(homeTeam);
  addTeamPlayerPaths(awayTeam);
  PrefetchWebAudioPaths(prefetch);
#endif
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
  queuedEventClips.clear();
  loadedPlayerNameIds.clear();
  loadedPlayerGoalIds.clear();
  cachedHomeTeam = nullptr;
  cachedAwayTeam = nullptr;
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
    queuedEventClips.emplace_back(event, name);
    const std::string relPath =
        ResolveAudioAssetPath("media/sounds/commentary/" + activeLang + "/" + name);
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
    if (loadedPlayerNameIds.find(pid) == loadedPlayerNameIds.end() &&
        playerNameClips.find(pid) == playerNameClips.end()) {
      Clip c;
      if (LoadSingleFile(ResolveAudioAssetPath("media/sounds/commentary/" + activeLang +
                                               "/players/p_" + idStr),
                         "commentary_player_" + idStr, c)) {
        playerNameClips.emplace(pid, c);
        loadedPlayerNameIds.insert(pid);
      }
    }
    if (loadedPlayerGoalIds.find(pid) == loadedPlayerGoalIds.end() &&
        playerGoalClips.find(pid) == playerGoalClips.end()) {
      Clip c;
      if (LoadSingleFile(ResolveAudioAssetPath("media/sounds/commentary/" + activeLang +
                                               "/players_goal/p_" + idStr + "_goal"),
                         "commentary_player_goal_" + idStr, c)) {
        playerGoalClips.emplace(pid, c);
        loadedPlayerGoalIds.insert(pid);
      }
    }
  }
}

void MatchCommentary::ReloadLazyWebClips() {
#ifdef __EMSCRIPTEN__
  if (!scene3D || activeLang == "off")
    return;
  // Re-try event clips not yet populated in their bucket
  for (const auto& item : queuedEventClips) {
    const std::string relPath =
        ResolveAudioAssetPath("media/sounds/commentary/" + activeLang + "/" + item.second);
    if (!std::filesystem::exists(relPath))
      continue;
    const std::string objName = "commentary_" + activeLang + "_" + item.second;
    auto& bucket = clips[static_cast<size_t>(item.first)];
    bool already = false;
    for (const auto& existing : bucket) {
      if (existing.sound && existing.sound->GetName() == objName) {
        already = true;
        break;
      }
    }
    if (!already) {
      Clip c;
      if (LoadSingleFile(relPath, objName, c)) {
        bucket.push_back(c);
      }
    }
  }
  LoadPlayerClips(cachedHomeTeam);
  LoadPlayerClips(cachedAwayTeam);
#endif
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
      event != CommentaryEvent::OwnGoal && event != CommentaryEvent::EqualizerGoal &&
      event != CommentaryEvent::GoAheadGoal && event != CommentaryEvent::FullTime) {
    if (now_ms + 1200 < busyUntil_ms)
      return;
  }

  const int pickIdx = static_cast<int>(random(0.0f, static_cast<float>(bucket.size()) - 0.01f));
  const size_t pick =
      static_cast<size_t>(std::max(0, std::min(pickIdx, static_cast<int>(bucket.size()) - 1)));
  const Clip& clip = bucket[pick];
  if (!clip.sound)
    return;

  const bool isGoalEv =
      (event == CommentaryEvent::Goal || event == CommentaryEvent::OwnGoal ||
       event == CommentaryEvent::EqualizerGoal || event == CommentaryEvent::GoAheadGoal);
  const float gainBoost = isGoalEv ? 2.45f : 2.20f;
  const float gainMax = isGoalEv ? 2.50f : 2.30f;
  clip.sound->SetPosition(listenerPos);
  clip.sound->SetGain(clamp(masterVol * commVol * gainBoost, 0.0f, gainMax));
  clip.sound->Poke(e_SystemType_Audio);

  lastPlayed_ms[idx] = now_ms;
  busyUntil_ms = now_ms + clip.duration_ms;

  // Schedule natural Play-by-Play <-> Analyst co-commentator reply after key moments
  if (!IsAnalystEvent(event)) {
    CommentaryEvent reply = CommentaryEvent::Count;
    if (event == CommentaryEvent::Goal || event == CommentaryEvent::EqualizerGoal ||
        event == CommentaryEvent::GoAheadGoal) {
      reply = CommentaryEvent::AnalystGoal;
    } else if (event == CommentaryEvent::Save) {
      reply = CommentaryEvent::AnalystSave;
    } else if (event == CommentaryEvent::Post) {
      reply = CommentaryEvent::AnalystPost;
    } else if (event == CommentaryEvent::CloseMiss) {
      reply = CommentaryEvent::AnalystCloseMiss;
    } else if (event == CommentaryEvent::YellowCard || event == CommentaryEvent::RedCard) {
      reply = CommentaryEvent::AnalystCard;
    } else if (event == CommentaryEvent::CounterAttack) {
      reply = CommentaryEvent::AnalystCounter;
    } else if (event == CommentaryEvent::LateDrama) {
      reply = CommentaryEvent::AnalystLateDrama;
    } else if (event == CommentaryEvent::LongRangeShot) {
      if (random(0.0f, 1.0f) < 0.45f)
        reply = CommentaryEvent::AnalystBanter;
    } else if (event == CommentaryEvent::Kickoff || event == CommentaryEvent::Ambient ||
               event == CommentaryEvent::MidfieldBattle ||
               event == CommentaryEvent::DominantLead) {
      if (random(0.0f, 1.0f) < 0.72f)
        reply = CommentaryEvent::AnalystBanter;
    }
    if (reply != CommentaryEvent::Count && !clips[static_cast<size_t>(reply)].empty()) {
      pendingFollowUpEvent = reply;
      pendingFollowUpTime_ms = busyUntil_ms + 280;
    }
  }
}

void MatchCommentary::Process(unsigned long now_ms, const Vector3& listenerPos) {
#ifdef __EMSCRIPTEN__
  if (activeLang != "off" && now_ms >= lastLazyPoll_ms + 400) {
    lastLazyPoll_ms = now_ms;
    const unsigned long curGen = GetWebAudioReadyGeneration();
    if (curGen != lastWebAudioGen) {
      lastWebAudioGen = curGen;
      ReloadLazyWebClips();
    }
  }
#endif
  if (pendingFollowUpEvent == CommentaryEvent::Count)
    return;
  if (now_ms >= pendingFollowUpTime_ms) {
    const CommentaryEvent ev = pendingFollowUpEvent;
    pendingFollowUpEvent = CommentaryEvent::Count;
    Trigger(ev, now_ms, listenerPos);
  }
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
    if (!clips[static_cast<size_t>(CommentaryEvent::AnalystGoal)].empty()) {
      pendingFollowUpEvent = CommentaryEvent::AnalystGoal;
      pendingFollowUpTime_ms = busyUntil_ms + 300;
    }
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
      return {ResolveAudioAssetPath("media/sounds/chants/fb_chant_1"),
              ResolveAudioAssetPath("media/sounds/chants/fb_chant_2"),
              ResolveAudioAssetPath("media/sounds/chants/fb_chant_3")};
    if (ContainsAny(n, {"galatasaray", "gs"}))
      return {ResolveAudioAssetPath("media/sounds/chants/gs_chant_1"),
              ResolveAudioAssetPath("media/sounds/chants/gs_chant_2"),
              ResolveAudioAssetPath("media/sounds/chants/gs_chant_3")};
    if (ContainsAny(n, {"besiktas", "beşiktaş", "bjk"}))
      return {ResolveAudioAssetPath("media/sounds/chants/bjk_chant_1"),
              ResolveAudioAssetPath("media/sounds/chants/bjk_chant_2"),
              ResolveAudioAssetPath("media/sounds/chants/bjk_chant_3")};
    if (ContainsAny(n, {"trabzon", "ts"}))
      return {ResolveAudioAssetPath("media/sounds/chants/ts_chant_1"),
              ResolveAudioAssetPath("media/sounds/chants/ts_chant_2"),
              ResolveAudioAssetPath("media/sounds/chants/ts_chant_3")};
    return {};
  };

  std::vector<std::string> chosen = chantsForTeam(homeTeam);
  if (chosen.empty())
    chosen = chantsForTeam(awayTeam);
  if (!chosen.empty() && std::filesystem::exists(chosen[0]))
    return chosen;
  return {ResolveAudioAssetPath("media/sounds/chants/chant_drums"),
          ResolveAudioAssetPath("media/sounds/chants/chant_ole"),
          ResolveAudioAssetPath("media/sounds/chants/chant_anthem")};
}

bool MatchCommentary::IsFenerbahceTeam(const TeamData* teamData) {
  if (!teamData)
    return false;
  const std::string name = LowerAscii(teamData->GetName() + " " + teamData->GetShortName());
  return ContainsAny(name, {"fenerbah", "fb"});
}

std::string MatchCommentary::GoalMusicPathForTeam(const TeamData* teamData) {
  if (!teamData)
    return ResolveAudioAssetPath("media/sounds/goal_music/goal_default");

  const std::string name = LowerAscii(teamData->GetName() + " " + teamData->GetShortName());
  if (ContainsAny(name, {"fenerbah", "fb"}))
    return ResolveAudioAssetPath("media/sounds/goal_music/goal_fenerbahce");
  if (ContainsAny(name, {"galatasaray", "gs"}))
    return ResolveAudioAssetPath("media/sounds/goal_music/goal_galatasaray");
  if (ContainsAny(name, {"besiktas", "beşiktaş", "bjk"}))
    return ResolveAudioAssetPath("media/sounds/goal_music/goal_besiktas");
  if (ContainsAny(name, {"trabzon"}))
    return ResolveAudioAssetPath("media/sounds/goal_music/goal_trabzonspor");
  if (ContainsAny(name, {"madrid", "barcelona", "atletico", "sevilla", "milan", "inter", "juve", "psg"}))
    return ResolveAudioAssetPath("media/sounds/goal_music/goal_madrid_barca");
  if (ContainsAny(name, {"bayern", "dortmund", "leverkusen", "leipzig"}))
    return ResolveAudioAssetPath("media/sounds/goal_music/goal_bayern_dortmund");
  if (ContainsAny(name, {"liverpool", "arsenal", "chelsea", "city", "united", "tottenham"}))
    return ResolveAudioAssetPath("media/sounds/goal_music/goal_premier");
  return ResolveAudioAssetPath("media/sounds/goal_music/goal_default");
}
