#ifndef _HPP_MENU_ONLINE_PAGE
#define _HPP_MENU_ONLINE_PAGE

#include <SDL3/SDL.h>

#include <string>
#include <vector>

#include "../../online/online_types.hpp"
#include "utils/gui2/page.hpp"
#include "utils/gui2/widgets/image.hpp"
#include "utils/gui2/windowmanager.hpp"

using namespace blunted;

class OnlinePage : public Gui2Page {
public:
  OnlinePage(Gui2WindowManager* windowManager, const Gui2PageData& pageData);
  virtual ~OnlinePage();

  virtual void OnGainFocus() override { needsRedraw = true; }
  virtual void OnLoseFocus() override;
  virtual void Exit() override;
  virtual void Process() override;
  virtual void ProcessWindowingEvent(WindowingEvent* event) override;
  virtual void ProcessKeyboardEvent(KeyboardEvent* event) override;

private:
  struct TeamOption {
    int id = 0;
    std::string name;
    std::string logoPath;
  };

  struct RectPct {
    float x = 0.0f;
    float y = 0.0f;
    float w = 0.0f;
    float h = 0.0f;
  };

  struct ClickTarget {
    RectPct rect;
    std::string action;
    int param = 0;
  };

  enum FocusField {
    kFieldNone = -1,
    kFieldAuthUser = 0,
    kFieldAuthPass = 1,
    kFieldGuestName = 2,
    kFieldCreateName = 3,
    kFieldCreatePass = 4,
    kFieldJoinKey = 5,
    kFieldJoinPass = 6,
    kFieldPromptPass = 7
  };

  void LoadTeamOptions();
  std::string FindTeamName(int teamId) const;
  std::string FindTeamLogo(int teamId) const;
  int FindTeamIndex(int teamId) const;

  void RenderCanvas();
  void RenderAuthView(SDL_Surface* dst, TTF_Font* font, int W, int H);
  void RenderLobbyView(SDL_Surface* dst, TTF_Font* font, int W, int H);
  void RenderLoungeView(SDL_Surface* dst, TTF_Font* font, int W, int H);

  void DrawInputBox(SDL_Surface* dst, TTF_Font* font, const RectPct& r, const std::string& label,
                    const std::string& value, bool password, FocusField fieldId,
                    const std::string& placeholder);
  void DrawActionButton(SDL_Surface* dst, TTF_Font* font, const RectPct& r, const std::string& text,
                        const std::string& action, int param, SDL_Color topCol, SDL_Color botCol,
                        SDL_Color borderCol, SDL_Color textCol, int fontSizePx = 0);

  void HandleAction(const std::string& action, int param);
  void MoveSelection(int dx, int dy);
  void ActivateSelectedTarget();
  void AppendCharToFocused(char ch);
  void AppendUtf8ToFocused(const std::string& utf8);
  void BackspaceFocused();
  void ClearFocused();
  void CycleFocus();
  void SubmitFocused();
  void LaunchOnlineMatch(int team1Id, int team2Id, bool isHost);
  void GoBackToMainMenu();

  std::string* ActiveBuffer(FocusField f);
  size_t MaxLenForField(FocusField f) const;
  void SyncTextInput(bool show);

  Gui2Image* canvas = nullptr;
  RectPct fieldRects[8]{};
  std::vector<TeamOption> teamOptions;
  std::vector<ClickTarget> clickTargets;

  int authTab = 0;  // 0 = Login, 1 = Register, 2 = Guest
  int selectedCreateTeamIdx = 0;
  int roomScroll = 0;
  int hoveredTargetIdx = -1;
  int selectedTargetIdx = 0;
  std::string lastViewKey;
  bool hoveredMusicPill = false;
  bool prevMouseDown = false;
  float prevMouseX = -1.0f;
  float prevMouseY = -1.0f;
  SDL_Rect musicPillHitPx{0, 0, 0, 0};

  FocusField focusedField = kFieldAuthUser;
  std::string authUsername;
  std::string authPassword;
  std::string guestNickname;
  std::string createRoomName;
  std::string createRoomPass;
  std::string joinKeyInput;
  std::string joinPassInput;

  bool showPasswordPrompt = false;
  online::OnlineRoom pendingPromptRoom;
  std::string promptPasswordInput;

  uint64_t lastSeenStateVersion = 0;
  unsigned long lastCaretBlink_ms = 0;
  bool lastTextInputActive = false;
  bool needsRedraw = true;
};

#endif
