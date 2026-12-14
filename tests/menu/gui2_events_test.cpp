#include <gtest/gtest.h>

#include "utils/gui2/events.hpp"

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
  kb.SetKeyRepeated(SDLK_a);
  kb.SetKeyRepeated(SDLK_BACKSPACE);

  EXPECT_EQ(kb.GetKeyRepeated().size(), 2u);
  EXPECT_EQ(kb.GetKeysymRepeated().size(), 2u);
  EXPECT_TRUE(kb.GetKeyRepeated(SDLK_a));
  EXPECT_TRUE(kb.GetKeyRepeated(SDLK_BACKSPACE));
}

