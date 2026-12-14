#include <gtest/gtest.h>

#include <cstring>

#include "managers/environmentmanager.hpp"
#include "managers/usereventmanager.hpp"
#include "utils/gui2/events.hpp"

void AddGamepad(int deviceIndex, int gamepadID) {
  (void)deviceIndex;
  (void)gamepadID;
}

void RemoveGamepad(int gamepadID) { (void)gamepadID; }

TEST(Gui2EventsTest, WindowingEventTabNextAndPrevFlags) {
  blunted::WindowingEvent evNext;
  EXPECT_FALSE(evNext.IsTabNext());
  EXPECT_FALSE(evNext.IsTabPrev());
  evNext.SetTabNext();
  EXPECT_TRUE(evNext.IsTabNext());
  EXPECT_FALSE(evNext.IsTabPrev());

  blunted::WindowingEvent evPrev;
  evPrev.SetTabPrev();
  EXPECT_FALSE(evPrev.IsTabNext());
  EXPECT_TRUE(evPrev.IsTabPrev());
}

TEST(Gui2EventsTest, KeyboardEventRepeatedKeysAreExposed) {
  blunted::KeyboardEvent kb;
  kb.SetKeyRepeated(SDLK_A);
  kb.SetKeyRepeated(SDLK_BACKSPACE);

  EXPECT_EQ(kb.GetKeyRepeated().size(), 2u);
  EXPECT_EQ(kb.GetKeysymRepeated().size(), 2u);
  EXPECT_TRUE(kb.GetKeyRepeated(SDLK_A));
  EXPECT_TRUE(kb.GetKeyRepeated(SDLK_BACKSPACE));
}

TEST(Gui2EventsTest, KeyboardEventTextInputAndFastTapKeyQueue) {
  blunted::KeyboardEvent kb;
  kb.SetTextInput("fb");
  kb.AppendTextInput("_1907");
  EXPECT_EQ(kb.GetTextInput(), "fb_1907");

  blunted::EnvironmentManager envMgr;
  blunted::UserEventManager uem;
  SDL_Event textEv{};
  textEv.type = SDL_EVENT_TEXT_INPUT;
  textEv.text.text = "Ali123";
  uem.InputSDLEvent(textEv);
  EXPECT_EQ(uem.ConsumeTextInput(), "Ali123");
  EXPECT_TRUE(uem.ConsumeTextInput().empty());

  // Simulate fast key tap (KEY_DOWN followed immediately by KEY_UP before frame poll)
  SDL_Event downEv{};
  downEv.type = SDL_EVENT_KEY_DOWN;
  downEv.key.key = SDLK_BACKSPACE;
  downEv.key.repeat = false;
  uem.InputSDLEvent(downEv);

  SDL_Event upEv{};
  upEv.type = SDL_EVENT_KEY_UP;
  upEv.key.key = SDLK_BACKSPACE;
  uem.InputSDLEvent(upEv);

  EXPECT_FALSE(uem.GetKeyboardState(SDLK_BACKSPACE));
  const auto queued = uem.ConsumePendingKeyDowns();
  ASSERT_EQ(queued.size(), 1u);
  EXPECT_EQ(queued[0], SDLK_BACKSPACE);
  EXPECT_TRUE(uem.ConsumePendingKeyDowns().empty());
}

