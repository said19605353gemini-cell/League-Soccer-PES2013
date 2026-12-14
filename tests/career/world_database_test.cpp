#include <gtest/gtest.h>

#include <sqlite3.h>
#include <filesystem>
#include <set>
#include <string>
#include <vector>

namespace {

const char* const kDbPath = "data/databases/default/database.sqlite";

class WorldDatabaseFixture : public ::testing::Test {
protected:
  void SetUp() override {
    ASSERT_EQ(sqlite3_open_v2(kDbPath, &db, SQLITE_OPEN_READONLY, nullptr), SQLITE_OK);
  }
  void TearDown() override { sqlite3_close(db); }

  int QueryInt(const std::string& sql) {
    sqlite3_stmt* stmt = nullptr;
    EXPECT_EQ(sqlite3_prepare_v2(db, sql.c_str(), -1, &stmt, nullptr), SQLITE_OK) << sql;
    int val = 0;
    if (stmt && sqlite3_step(stmt) == SQLITE_ROW) {
      val = sqlite3_column_int(stmt, 0);
    }
    sqlite3_finalize(stmt);
    return val;
  }

  sqlite3* db = nullptr;
};

TEST_F(WorldDatabaseFixture, HasWorldLeaguesClubsAndNationalTeamsWithFifa27Squads) {
  EXPECT_GE(QueryInt("SELECT COUNT(*) FROM leagues"), 14);
  EXPECT_GE(QueryInt("SELECT COUNT(*) FROM teams"), 71);
  EXPECT_GE(QueryInt("SELECT COUNT(*) FROM players"), 1278);

  // Original IDs 1..22 must remain intact
  EXPECT_EQ(QueryInt("SELECT COUNT(*) FROM teams WHERE id >= 1 AND id <= 22"), 22);

  // National Teams league (id 14) must have at least 16 nations
  EXPECT_GE(QueryInt("SELECT COUNT(*) FROM teams WHERE league_id = 14"), 16);

  // Sample major clubs & national teams exist with valid squads
  EXPECT_EQ(QueryInt("SELECT COUNT(*) FROM teams WHERE shortname IN ('BRA', 'ARG', 'TUR', 'RMA', 'BAY', 'PSG')"),
            6);
}

TEST_F(WorldDatabaseFixture, AllTeamsHaveValidKtx2CrestsAndHomeAwayKits) {
  namespace fs = std::filesystem;
  const fs::path root = fs::path(kDbPath).parent_path();
  sqlite3_stmt* stmt = nullptr;
  ASSERT_EQ(sqlite3_prepare_v2(db, "SELECT id, name, logo_url, kit_url FROM teams", -1, &stmt, nullptr),
            SQLITE_OK);
  int checked = 0;
  while (sqlite3_step(stmt) == SQLITE_ROW) {
    const std::string name = reinterpret_cast<const char*>(sqlite3_column_text(stmt, 1));
    const std::string logo = reinterpret_cast<const char*>(sqlite3_column_text(stmt, 2));
    const std::string kit = reinterpret_cast<const char*>(sqlite3_column_text(stmt, 3));
    EXPECT_NE(logo.find(".ktx2"), std::string::npos) << name;
    EXPECT_TRUE(fs::exists(root / logo)) << name << " missing " << logo;
    EXPECT_TRUE(fs::exists(root / (kit + "_kit_01.ktx2"))) << name << " missing kit 01";
    EXPECT_TRUE(fs::exists(root / (kit + "_kit_02.ktx2"))) << name << " missing kit 02";
    ++checked;
  }
  sqlite3_finalize(stmt);
  EXPECT_GE(checked, 71);
}

}  // namespace

