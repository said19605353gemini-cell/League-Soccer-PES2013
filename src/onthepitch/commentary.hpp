#ifndef _HPP_ONTHEPITCH_COMMENTARY
#define _HPP_ONTHEPITCH_COMMENTARY

#include <array>
#include <memory>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <utility>
#include <vector>

#include "scene/objects/sound.hpp"
#include "scene/scene3d/scene3d.hpp"

using namespace blunted;

enum class CommentaryEvent {
  Kickoff = 0,
  Goal,
  OwnGoal,
  EqualizerGoal,
  GoAheadGoal,
  Shot,
  GoodShot,
  LongRangeShot,
  CloseMiss,
  Save,
  Post,
  Attack,
  CounterAttack,
  PenaltyBoxDanger,
  GoodPass,
  Cross,
  Tackle,
  Foul,
  FreeKick,
  YellowCard,
  RedCard,
  Corner,
  Offside,
  HalfTime,
  SecondHalf,
  FullTime,
  LateDrama,
  DominantLead,
  MidfieldBattle,
  Ambient,
  AnalystGoal,
  AnalystSave,
  AnalystPost,
  AnalystCloseMiss,
  AnalystCard,
  AnalystCounter,
  AnalystLateDrama,
  AnalystBanter,
  Count
};

class TeamData;

class MatchCommentary {
public:
  MatchCommentary() = default;
  ~MatchCommentary();

  void Init(const std::shared_ptr<Scene3D>& scene3D, bool isFenerbahceMatch = false,
            TeamData* homeTeam = nullptr, TeamData* awayTeam = nullptr);
  void Exit();

  // Triggers a commentary clip respecting priority and cooldowns.
  void Trigger(CommentaryEvent event, unsigned long now_ms, const Vector3& listenerPos);

  // Advances duo co-commentator follow-up dialogue cleanly on the game loop.
  void Process(unsigned long now_ms, const Vector3& listenerPos);

  // Calls a player by database ID (or excited goal call if isGoal == true).
  bool TriggerPlayer(int playerDatabaseID, bool isGoal, unsigned long now_ms,
                     const Vector3& listenerPos);

  bool IsSpeaking(unsigned long now_ms) const { return now_ms < busyUntil_ms; }
  std::string GetActiveLanguage() const { return activeLang; }

  // Helper returning club-specific goal celebration music path.
  static std::string GoalMusicPathForTeam(const TeamData* teamData);

  // Returns 3 team-specific stadium march/chant WAV paths for a fixture.
  static std::vector<std::string> ChantPathsForMatch(const TeamData* homeTeam,
                                                     const TeamData* awayTeam);

  // Returns true if the team is Fenerbahce (for club-specific chants & remarks).
  static bool IsFenerbahceTeam(const TeamData* teamData);

private:
  struct Clip {
    boost::intrusive_ptr<Sound> sound;
    unsigned long duration_ms = 2200;
  };

  void LoadClips(CommentaryEvent event, const std::vector<std::string>& names);
  void LoadPlayerClips(TeamData* team);
  void ReloadLazyWebClips();
  bool LoadSingleFile(const std::string& relPath, const std::string& objName, Clip& outClip);

  std::shared_ptr<Scene3D> scene3D;
  std::string activeLang = "off";
  TeamData* cachedHomeTeam = nullptr;
  TeamData* cachedAwayTeam = nullptr;
  std::vector<std::pair<CommentaryEvent, std::string>> queuedEventClips;
  std::unordered_set<int> loadedPlayerNameIds;
  std::unordered_set<int> loadedPlayerGoalIds;
  unsigned long lastWebAudioGen = 0;
  unsigned long lastLazyPoll_ms = 0;
  std::array<std::vector<Clip>, static_cast<size_t>(CommentaryEvent::Count)> clips;
  std::array<unsigned long, static_cast<size_t>(CommentaryEvent::Count)> lastPlayed_ms{};
  std::unordered_map<int, Clip> playerNameClips;
  std::unordered_map<int, Clip> playerGoalClips;
  unsigned long lastPlayerCall_ms = 0;
  int lastCalledPlayerId = -1;
  unsigned long busyUntil_ms = 0;
  CommentaryEvent pendingFollowUpEvent = CommentaryEvent::Count;
  unsigned long pendingFollowUpTime_ms = 0;
};

#endif
