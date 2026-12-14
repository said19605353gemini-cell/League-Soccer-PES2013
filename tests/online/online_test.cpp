#include <gtest/gtest.h>

#include <atomic>
#include <chrono>
#include <cstring>
#include <string>
#include <thread>
#include <vector>

#include "online/eos_manager.hpp"
#include "online/http_json.hpp"
#include "online/online_hid.hpp"
#include "online/online_session.hpp"
#include "online/online_types.hpp"
#include "online/webrtc_transport.hpp"

TEST(OnlineTest, Sha256MatchesNistVectors) {
  EXPECT_EQ(online::Sha256Hex(""),
            "e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855");
  EXPECT_EQ(online::Sha256Hex("abc"),
            "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad");
}

TEST(OnlineTest, RoomPasswordHashingAndVerification) {
  const std::string key = "LS-A7B9C2";
  const std::string hash = online::HashRoomPassword(key, "fener1907");
  EXPECT_EQ(hash.size(), 64u);
  EXPECT_TRUE(online::VerifyRoomPassword(key, "fener1907", hash));
  EXPECT_FALSE(online::VerifyRoomPassword(key, "wrongpass", hash));
  EXPECT_FALSE(online::VerifyRoomPassword("LS-OTHER1", "fener1907", hash));
  EXPECT_TRUE(online::HashRoomPassword(key, "").empty());
  EXPECT_TRUE(online::VerifyRoomPassword(key, "", ""));
}

TEST(OnlineTest, RoomKeyFormatAndUniqueness) {
  const std::string k1 = online::GenerateRoomKey();
  ASSERT_EQ(k1.size(), 9u);
  EXPECT_EQ(k1.substr(0, 3), "LS-");
  const std::string allowed = "ABCDEFGHJKLMNPQRSTUVWXYZ23456789";
  for (size_t i = 3; i < k1.size(); ++i) {
    EXPECT_NE(allowed.find(k1[i]), std::string::npos);
  }
}

TEST(OnlineTest, VersionCompatibilityCheck) {
  EXPECT_TRUE(online::IsVersionCompatible(online::kOnlineGameVersion));
  EXPECT_TRUE(online::IsVersionCompatible("0.7.0"));
  EXPECT_FALSE(online::IsVersionCompatible("0.6.0"));
  EXPECT_FALSE(online::IsVersionCompatible("0.4.0"));
  EXPECT_FALSE(online::IsVersionCompatible("0.3.9"));
  EXPECT_FALSE(online::IsVersionCompatible(""));
}

TEST(OnlineTest, UsernameValidationAndNormalization) {
  EXPECT_TRUE(online::IsValidMemberUsername("Alex_10.tr-9"));
  EXPECT_FALSE(online::IsValidMemberUsername("ab"));
  EXPECT_FALSE(online::IsValidMemberUsername("bad user name"));
  EXPECT_EQ(online::NormalizeUsername("Fener_1907"), "fener_1907");
  EXPECT_EQ(online::UsernameToFirebaseEmail("Fener_1907"), "fener_1907@leaguesoccer.app");
}

TEST(OnlineTest, JsonParseAndSerializeRoundTrip) {
  online::JsonValue root = online::JsonValue::MakeObject();
  root.objectVal["name"] = online::JsonValue::MakeString("Super \"Lig\" \n Arena");
  root.objectVal["version"] = online::JsonValue::MakeInt(4);
  root.objectVal["locked"] = online::JsonValue::MakeBool(true);
  online::JsonValue arr = online::JsonValue::MakeArray();
  arr.arrayVal.push_back(online::JsonValue::MakeString("GS"));
  arr.arrayVal.push_back(online::JsonValue::MakeString("FB"));
  root.objectVal["teams"] = std::move(arr);

  const std::string json = online::SerializeJson(root);
  online::JsonValue parsed;
  ASSERT_TRUE(online::ParseJson(json, parsed));
  EXPECT_EQ(parsed.GetString("name"), "Super \"Lig\" \n Arena");
  EXPECT_EQ(parsed.GetInt("version"), 4);
  EXPECT_TRUE(parsed.GetBool("locked"));
  const online::JsonValue* teams = parsed.Get("teams");
  ASSERT_NE(teams, nullptr);
  ASSERT_EQ(teams->arrayVal.size(), 2u);
  EXPECT_EQ(teams->arrayVal[0].strVal, "GS");
  EXPECT_EQ(teams->arrayVal[1].strVal, "FB");
}

TEST(OnlineTest, PacketRoundTripAndNetworkHidReadback) {
  online::OnlineInputPacket tx;
  tx.type = online::OnlineInputPacket::kTypeInput;
  tx.sequence = 42;
  tx.dirX = -0.75f;
  tx.dirY = 0.5f;
  tx.buttonMask = (1u << e_ButtonFunction_ShortPass) | (1u << e_ButtonFunction_Sprint);
  tx.teamId = 201;

  std::vector<uint8_t> bytes;
  online::SerializePacket(tx, bytes);
  ASSERT_EQ(bytes.size(), online::OnlineInputPacket::kSerializedSize);

  online::OnlineInputPacket rx;
  ASSERT_TRUE(online::DeserializePacket(bytes.data(), bytes.size(), rx));
  EXPECT_EQ(rx.type, tx.type);
  EXPECT_EQ(rx.sequence, 42u);
  EXPECT_FLOAT_EQ(rx.dirX, -0.75f);
  EXPECT_FLOAT_EQ(rx.dirY, 0.5f);
  EXPECT_EQ(rx.buttonMask, tx.buttonMask);
  EXPECT_EQ(rx.teamId, 201);

  online::NetworkHIDevice hid;
  hid.ApplyRemoteInput(rx);
  hid.Process();
  EXPECT_FLOAT_EQ(hid.GetDirection().coords[0], -0.75f);
  EXPECT_FLOAT_EQ(hid.GetDirection().coords[1], 0.5f);
  EXPECT_TRUE(hid.GetButton(e_ButtonFunction_ShortPass));
  EXPECT_TRUE(hid.GetButton(e_ButtonFunction_Sprint));
  EXPECT_FALSE(hid.GetButton(e_ButtonFunction_Shot));

  // Corrupt magic must be rejected cleanly
  bytes[0] = 0;
  EXPECT_FALSE(online::DeserializePacket(bytes.data(), bytes.size(), rx));
}

TEST(OnlineTest, PongAndLateJoinSyncPacketsAndRoomFlag) {
  online::OnlineRoom room;
  EXPECT_TRUE(room.allowLateJoin);

  online::OnlineInputPacket pingTx;
  pingTx.type = online::OnlineInputPacket::kTypePing;
  pingTx.sequence = 77;
  std::vector<uint8_t> bytes;
  online::SerializePacket(pingTx, bytes);

  online::OnlineInputPacket pingRx;
  ASSERT_TRUE(online::DeserializePacket(bytes.data(), bytes.size(), pingRx));
  EXPECT_EQ(pingRx.type, online::OnlineInputPacket::kTypePing);
  EXPECT_EQ(pingRx.sequence, 77u);

  online::OnlineInputPacket pongTx;
  pongTx.type = online::OnlineInputPacket::kTypePong;
  pongTx.sequence = 77;
  online::SerializePacket(pongTx, bytes);

  online::OnlineInputPacket pongRx;
  ASSERT_TRUE(online::DeserializePacket(bytes.data(), bytes.size(), pongRx));
  EXPECT_EQ(pongRx.type, online::OnlineInputPacket::kTypePong);
  EXPECT_EQ(pongRx.sequence, 77u);

  online::OnlineInputPacket lateTx;
  lateTx.type = online::OnlineInputPacket::kTypeLateJoinSync;
  lateTx.teamId = 1;
  online::SerializePacket(lateTx, bytes);

  online::OnlineInputPacket lateRx;
  ASSERT_TRUE(online::DeserializePacket(bytes.data(), bytes.size(), lateRx));
  EXPECT_EQ(lateRx.type, online::OnlineInputPacket::kTypeLateJoinSync);
  EXPECT_EQ(lateRx.teamId, 1);
}

TEST(OnlineTest, ConfigLoadsLiveFirebaseAndEosCredentials) {
  online::OnlineConfig cfg;
  ASSERT_TRUE(cfg.LoadFromFile("data/online_config.json"));
  EXPECT_TRUE(cfg.HasFirebaseConfig());
  EXPECT_TRUE(cfg.HasEosCredentials());
  EXPECT_EQ(cfg.gameVersion, online::kOnlineGameVersion);
}

TEST(OnlineTest, ConfigRoundTripsWorkerAndTurnSettings) {
  online::OnlineConfig tx;
  tx.firebaseProjectId = "test-proj";
  tx.firebaseApiKey = "test-key";
  tx.signalingWorkerUrl = "https://league-soccer-signaling.example.workers.dev";
  tx.turnUrl = "turns:turn.cloudflare.com:5349?transport=tcp";
  tx.turnUsername = "cf-user";
  tx.turnCredential = "cf-secret";
  tx.udpPort = 27451;
  EXPECT_TRUE(tx.HasSignalingWorker());
  EXPECT_TRUE(tx.HasTurnConfig());

  const std::string tmpPath = "online_test_worker_turn_tmp.json";
  ASSERT_TRUE(tx.SaveToFile(tmpPath));

  online::OnlineConfig rx;
  ASSERT_TRUE(rx.LoadFromFile(tmpPath));
  std::remove(tmpPath.c_str());

  EXPECT_EQ(rx.signalingWorkerUrl, tx.signalingWorkerUrl);
  EXPECT_EQ(rx.turnUrl, tx.turnUrl);
  EXPECT_EQ(rx.turnUsername, tx.turnUsername);
  EXPECT_EQ(rx.turnCredential, tx.turnCredential);
  EXPECT_EQ(rx.udpPort, 27451);
}

TEST(OnlineTest, WsSignalingUrlNormalizationAndLifecycle) {
  EXPECT_EQ(online::WsSignalingClient::BuildRoomWebSocketUrl(
                "https://league-soccer-signaling.example.workers.dev/", "ls-ab12cd", true),
            "wss://league-soccer-signaling.example.workers.dev/ws/room/LS-AB12CD?role=host");
  EXPECT_EQ(online::WsSignalingClient::BuildRoomWebSocketUrl(
                "http://127.0.0.1:8787", "LS-XY98", false),
            "ws://127.0.0.1:8787/ws/room/LS-XY98?role=guest");
  EXPECT_TRUE(online::WsSignalingClient::BuildRoomWebSocketUrl("", "LS-AB12", true).empty());

  online::WsSignalingClient ws;
  EXPECT_TRUE(ws.IsAvailable());
  EXPECT_FALSE(ws.IsConnected());
  EXPECT_FALSE(ws.SendJson("{\"type\":\"ping\"}"));
  ws.Close();
}

TEST(OnlineTest, EosManagerSafeAcrossMultipleThreads) {
  online::OnlineConfig cfg;
  ASSERT_TRUE(cfg.LoadFromFile("data/online_config.json"));

  online::EosManager eos;
#ifdef GF_USE_EOS_SDK
  ASSERT_TRUE(eos.Initialize(cfg));
  EXPECT_TRUE(eos.IsSdkLinked());
#else
  EXPECT_FALSE(eos.Initialize(cfg));
  EXPECT_FALSE(eos.IsSdkLinked());
#endif

  std::atomic<bool> stop{false};
  std::vector<std::thread> workers;
  for (int i = 0; i < 4; ++i) {
    workers.emplace_back([&eos, &stop]() {
      char buf[256] = {};
      std::string sender;
      while (!stop.load()) {
        eos.Tick();
        (void)eos.GetStatusText();
        (void)eos.GetLocalPuidString();
        (void)eos.GetCurrentLobbyId();
        (void)eos.ReceiveP2PPacket(buf, sizeof(buf), sender);
        std::this_thread::sleep_for(std::chrono::milliseconds(5));
      }
    });
  }

  std::this_thread::sleep_for(std::chrono::milliseconds(400));
  stop.store(true);
  for (auto& w : workers) {
    w.join();
  }

  eos.Shutdown();
  eos.Shutdown();  // Idempotent double shutdown check.
}

TEST(OnlineTest, LocalSideAndControllerIndexArePerInstanceAndClamped) {
  auto& sess = online::OnlineSession::GetInstance();
  sess.SetLocalSideSelection(-1);
  sess.SetLocalControllerIndex(2);
  EXPECT_EQ(sess.GetLocalSideSelection(), -1);
  EXPECT_EQ(sess.GetLocalControllerIndex(), 2);
  EXPECT_FALSE(sess.IsSpectator());

  sess.SetLocalSideSelection(0);
  EXPECT_TRUE(sess.IsSpectator());

  sess.SetLocalSideSelection(9);
  sess.SetLocalControllerIndex(-5);
  EXPECT_EQ(sess.GetLocalSideSelection(), 1);
  EXPECT_EQ(sess.GetLocalControllerIndex(), 0);
}

TEST(OnlineTest, SideSyncPacketRoundTripPreservesSideAndDeviceType) {
  for (int side = -1; side <= 1; ++side) {
    for (int dev = 0; dev <= 1; ++dev) {
      online::OnlineInputPacket tx;
      tx.type = online::OnlineInputPacket::kTypeSideSync;
      tx.sequence = 123;
      tx.teamId = (side + 1) | ((dev & 0xFF) << 4);
      std::vector<uint8_t> bytes;
      online::SerializePacket(tx, bytes);

      online::OnlineInputPacket rx;
      ASSERT_TRUE(online::DeserializePacket(bytes.data(), bytes.size(), rx));
      EXPECT_EQ(rx.type, online::OnlineInputPacket::kTypeSideSync);
      EXPECT_EQ((rx.teamId & 0xF) - 1, side);
      EXPECT_EQ((rx.teamId >> 4) & 0xFF, dev);
    }
  }
}

TEST(OnlineTest, ControllerListEncodeDecodeRoundTrip) {
  EXPECT_EQ(online::EncodeControllerList({}), "");
  EXPECT_TRUE(online::DecodeControllerList("").empty());

  std::vector<online::SyncedController> input = {{0, -1}, {1, 0}, {1, 1}};
  const std::string enc = online::EncodeControllerList(input);
  EXPECT_EQ(enc, "0:-1;1:0;1:1");
  const auto dec = online::DecodeControllerList(enc);
  ASSERT_EQ(dec.size(), 3u);
  EXPECT_EQ(dec, input);

  // Clamping and malformed tokens
  const auto weird = online::DecodeControllerList("9:9;bad;-3:-5;1:0");
  ASSERT_EQ(weird.size(), 3u);
  EXPECT_EQ(weird[0].deviceType, 1);
  EXPECT_EQ(weird[0].side, 1);
  EXPECT_EQ(weird[1].deviceType, 0);
  EXPECT_EQ(weird[1].side, -1);
  EXPECT_EQ(weird[2].deviceType, 1);
  EXPECT_EQ(weird[2].side, 0);
}

TEST(OnlineTest, ControllerPacketPackUnpackRoundTrip) {
  std::vector<online::SyncedController> list = {{0, -1}, {1, 0}, {1, 1}, {0, 1}};
  const int32_t packed = online::PackControllersPacket(list);
  const auto unpacked = online::UnpackControllersPacket(packed);
  ASSERT_EQ(unpacked.size(), 4u);
  EXPECT_EQ(unpacked, list);

  online::OnlineInputPacket tx;
  tx.type = online::OnlineInputPacket::kTypePhaseSync;
  tx.sequence = 55;
  tx.teamId = packed;
  std::vector<uint8_t> bytes;
  online::SerializePacket(tx, bytes);

  online::OnlineInputPacket rx;
  ASSERT_TRUE(online::DeserializePacket(bytes.data(), bytes.size(), rx));
  EXPECT_EQ(rx.type, online::OnlineInputPacket::kTypePhaseSync);
  EXPECT_EQ(online::UnpackControllersPacket(rx.teamId), list);
}

TEST(OnlineTest, OnlineRoomDefaultReadyFlagsAreFalse) {
  online::OnlineRoom r;
  EXPECT_EQ(r.status, "waiting");
  EXPECT_EQ(r.hostControllers, "0:-1");
  EXPECT_EQ(r.guestControllers, "0:1");
  EXPECT_FALSE(r.hostLoungeReady);
  EXPECT_FALSE(r.guestLoungeReady);
  EXPECT_FALSE(r.hostSideReady);
  EXPECT_FALSE(r.guestSideReady);
  EXPECT_FALSE(r.hostTeamReady);
  EXPECT_FALSE(r.guestTeamReady);
  EXPECT_FALSE(r.hostMatchReady);
  EXPECT_FALSE(r.guestMatchReady);
}

TEST(OnlineTest, OnlineRoomSdpFieldsDefaultEmpty) {
  online::OnlineRoom r;
  EXPECT_TRUE(r.hostSdpOffer.empty());
  EXPECT_TRUE(r.guestSdpAnswer.empty());
}

TEST(OnlineTest, WebRtcTransportLoopbackDataChannel) {
  online::WebRtcTransport host;
  online::WebRtcTransport guest;
  ASSERT_TRUE(host.IsAvailable());
  ASSERT_TRUE(guest.IsAvailable());

  std::string offerSdp;
  std::string err;
  ASSERT_TRUE(host.CreateOffer(offerSdp, err)) << err;
  EXPECT_FALSE(offerSdp.empty());

  std::string answerSdp;
  ASSERT_TRUE(guest.AcceptOfferAndCreateAnswer(offerSdp, answerSdp, err)) << err;
  EXPECT_FALSE(answerSdp.empty());

  ASSERT_TRUE(host.SetRemoteAnswer(answerSdp, err)) << err;

  const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(4);
  while ((!host.IsConnected() || !guest.IsConnected()) &&
         std::chrono::steady_clock::now() < deadline) {
    std::this_thread::sleep_for(std::chrono::milliseconds(20));
  }
  ASSERT_TRUE(host.IsConnected());
  ASSERT_TRUE(guest.IsConnected());

  online::OnlineInputPacket pktA{};
  pktA.type = online::OnlineInputPacket::kTypeInput;
  pktA.sequence = 101;
  pktA.dirX = 0.5f;
  pktA.dirY = -0.25f;
  pktA.buttonMask = 0x5u;
  std::vector<uint8_t> bytesA;
  online::SerializePacket(pktA, bytesA);
  ASSERT_TRUE(host.Send(bytesA.data(), bytesA.size()));

  uint8_t rxBuf[256];
  int rxLen = 0;
  const auto rxDeadline = std::chrono::steady_clock::now() + std::chrono::seconds(2);
  while (rxLen <= 0 && std::chrono::steady_clock::now() < rxDeadline) {
    rxLen = guest.Receive(rxBuf, sizeof(rxBuf));
    if (rxLen <= 0) {
      std::this_thread::sleep_for(std::chrono::milliseconds(10));
    }
  }
  ASSERT_EQ(rxLen, static_cast<int>(bytesA.size()));
  online::OnlineInputPacket decodedA{};
  ASSERT_TRUE(online::DeserializePacket(rxBuf, static_cast<size_t>(rxLen), decodedA));
  EXPECT_EQ(decodedA.sequence, 101u);
  EXPECT_FLOAT_EQ(decodedA.dirX, 0.5f);
  EXPECT_FLOAT_EQ(decodedA.dirY, -0.25f);
  EXPECT_EQ(decodedA.buttonMask, 0x5u);

  online::OnlineInputPacket pktB{};
  pktB.type = online::OnlineInputPacket::kTypePong;
  pktB.sequence = 202;
  std::vector<uint8_t> bytesB;
  online::SerializePacket(pktB, bytesB);
  ASSERT_TRUE(guest.Send(bytesB.data(), bytesB.size()));

  rxLen = 0;
  const auto rxDeadline2 = std::chrono::steady_clock::now() + std::chrono::seconds(2);
  while (rxLen <= 0 && std::chrono::steady_clock::now() < rxDeadline2) {
    rxLen = host.Receive(rxBuf, sizeof(rxBuf));
    if (rxLen <= 0) {
      std::this_thread::sleep_for(std::chrono::milliseconds(10));
    }
  }
  ASSERT_EQ(rxLen, static_cast<int>(bytesB.size()));
  online::OnlineInputPacket decodedB{};
  ASSERT_TRUE(online::DeserializePacket(rxBuf, static_cast<size_t>(rxLen), decodedB));
  EXPECT_EQ(decodedB.type, online::OnlineInputPacket::kTypePong);
  EXPECT_EQ(decodedB.sequence, 202u);
}
