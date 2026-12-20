#include "firebase_client.hpp"

#include <algorithm>
#include <cctype>
#include <cstdio>

#include "http_json.hpp"

namespace online {

namespace {

JsonValue FsStr(const std::string& s) {
  JsonValue v = JsonValue::MakeObject();
  v.objectVal["stringValue"] = JsonValue::MakeString(s);
  return v;
}

JsonValue FsInt(int64_t n) {
  JsonValue v = JsonValue::MakeObject();
  v.objectVal["integerValue"] = JsonValue::MakeString(std::to_string(n));
  return v;
}

JsonValue FsBool(bool b) {
  JsonValue v = JsonValue::MakeObject();
  v.objectVal["booleanValue"] = JsonValue::MakeBool(b);
  return v;
}

std::string ReadFsStr(const JsonValue* fields, const std::string& key, const std::string& def = "") {
  if (!fields)
    return def;
  const JsonValue* f = fields->Get(key);
  if (!f)
    return def;
  return f->GetString("stringValue", def);
}

int64_t ReadFsInt(const JsonValue* fields, const std::string& key, int64_t def = 0) {
  if (!fields)
    return def;
  const JsonValue* f = fields->Get(key);
  if (!f)
    return def;
  return f->GetInt("integerValue", def);
}

bool ReadFsBool(const JsonValue* fields, const std::string& key, bool def = false) {
  if (!fields)
    return def;
  const JsonValue* f = fields->Get(key);
  if (!f)
    return def;
  return f->GetBool("booleanValue", def);
}

std::string ExtractFirebaseError(const std::string& respBody, int statusCode) {
  JsonValue j;
  if (ParseJson(respBody, j)) {
    const JsonValue* errObj = j.Get("error");
    if (errObj) {
      const std::string msg = errObj->GetString("message");
      if (msg == "EMAIL_EXISTS")
        return "Bu kullanici adi zaten kayitli.";
      if (msg == "INVALID_LOGIN_CREDENTIALS" || msg == "INVALID_PASSWORD" ||
          msg == "EMAIL_NOT_FOUND")
        return "Kullanici adi veya sifre hatali.";
      if (msg.find("WEAK_PASSWORD") != std::string::npos)
        return "Sifre en az 6 karakter olmalidir.";
      if (msg == "TOO_MANY_ATTEMPTS_TRY_LATER")
        return "Cok fazla deneme. Lutfen biraz bekleyin.";
      if (!msg.empty())
        return msg;
    }
  }
  return "Sunucu hatasi (HTTP " + std::to_string(statusCode) + ")";
}

JsonValue RoomToFieldsJson(const OnlineRoom& room) {
  JsonValue fields = JsonValue::MakeObject();
  fields.objectVal["roomId"] = FsStr(room.roomId);
  fields.objectVal["roomKey"] = FsStr(room.roomKey);
  fields.objectVal["roomName"] = FsStr(room.roomName);
  fields.objectVal["version"] = FsStr(room.version);
  fields.objectVal["hasPassword"] = FsBool(room.hasPassword);
  fields.objectVal["passwordHash"] = FsStr(room.passwordHash);
  fields.objectVal["hostUid"] = FsStr(room.hostUid);
  fields.objectVal["hostName"] = FsStr(room.hostName);
  fields.objectVal["hostTeamId"] = FsInt(room.hostTeamId);
  fields.objectVal["hostSide"] = FsInt(room.hostSide);
  fields.objectVal["hostDeviceType"] = FsInt(room.hostDeviceType);
  fields.objectVal["hostControllers"] = FsStr(room.hostControllers);
  fields.objectVal["hostLoungeReady"] = FsBool(room.hostLoungeReady);
  fields.objectVal["hostSideReady"] = FsBool(room.hostSideReady);
  fields.objectVal["hostTeamReady"] = FsBool(room.hostTeamReady);
  fields.objectVal["hostMatchReady"] = FsBool(room.hostMatchReady);
  fields.objectVal["hostEndpoint"] = FsStr(room.hostEndpoint);
  fields.objectVal["hostEosPuid"] = FsStr(room.hostEosPuid);
  fields.objectVal["eosLobbyId"] = FsStr(room.eosLobbyId);
  fields.objectVal["hostSdpOffer"] = FsStr(room.hostSdpOffer);
  fields.objectVal["guestUid"] = FsStr(room.guestUid);
  fields.objectVal["guestName"] = FsStr(room.guestName);
  fields.objectVal["guestTeamId"] = FsInt(room.guestTeamId);
  fields.objectVal["guestSide"] = FsInt(room.guestSide);
  fields.objectVal["guestDeviceType"] = FsInt(room.guestDeviceType);
  fields.objectVal["guestControllers"] = FsStr(room.guestControllers);
  fields.objectVal["guestLoungeReady"] = FsBool(room.guestLoungeReady);
  fields.objectVal["guestSideReady"] = FsBool(room.guestSideReady);
  fields.objectVal["guestTeamReady"] = FsBool(room.guestTeamReady);
  fields.objectVal["guestMatchReady"] = FsBool(room.guestMatchReady);
  fields.objectVal["guestEndpoint"] = FsStr(room.guestEndpoint);
  fields.objectVal["guestEosPuid"] = FsStr(room.guestEosPuid);
  fields.objectVal["guestSdpAnswer"] = FsStr(room.guestSdpAnswer);
  fields.objectVal["status"] = FsStr(room.status);
  fields.objectVal["createdAt"] = FsInt(room.createdAtMs);
  fields.objectVal["updatedAt"] = FsInt(room.updatedAtMs);
  fields.objectVal["hostHeartbeatMs"] = FsInt(room.hostHeartbeatMs);
  fields.objectVal["guestHeartbeatMs"] = FsInt(room.guestHeartbeatMs);
  fields.objectVal["matchDurationTenths"] = FsInt(room.matchDurationTenths);
  fields.objectVal["matchDifficultyTenths"] = FsInt(room.matchDifficultyTenths);
  fields.objectVal["matchStadium"] = FsInt(room.matchStadium);
  fields.objectVal["matchBall"] = FsInt(room.matchBall);
  fields.objectVal["matchTimeOfDay"] = FsInt(room.matchTimeOfDay);
  fields.objectVal["matchWeather"] = FsInt(room.matchWeather);
  fields.objectVal["homeKit"] = FsInt(room.homeKit);
  fields.objectVal["awayKit"] = FsInt(room.awayKit);
  fields.objectVal["savedScoreHome"] = FsInt(room.savedScoreHome);
  fields.objectVal["savedScoreAway"] = FsInt(room.savedScoreAway);
  fields.objectVal["savedMatchTimeMs"] = FsInt(room.savedMatchTimeMs);
  fields.objectVal["savedMatchPhase"] = FsInt(room.savedMatchPhase);

  JsonValue doc = JsonValue::MakeObject();
  doc.objectVal["fields"] = std::move(fields);
  return doc;
}

bool FieldsJsonToRoom(const JsonValue& doc, OnlineRoom& outRoom) {
  const JsonValue* fields = doc.Get("fields");
  if (!fields)
    return false;
  outRoom.roomId = ReadFsStr(fields, "roomId");
  if (outRoom.roomId.empty()) {
    const std::string name = doc.GetString("name");
    const size_t slash = name.find_last_of('/');
    if (slash != std::string::npos) {
      outRoom.roomId = name.substr(slash + 1);
    }
  }
  outRoom.roomKey = ReadFsStr(fields, "roomKey");
  outRoom.roomName = ReadFsStr(fields, "roomName");
  outRoom.version = ReadFsStr(fields, "version");
  outRoom.hasPassword = ReadFsBool(fields, "hasPassword", false);
  outRoom.passwordHash = ReadFsStr(fields, "passwordHash");
  outRoom.hostUid = ReadFsStr(fields, "hostUid");
  outRoom.hostName = ReadFsStr(fields, "hostName");
  outRoom.hostTeamId = static_cast<int>(ReadFsInt(fields, "hostTeamId", 201));
  outRoom.hostSide = static_cast<int>(ReadFsInt(fields, "hostSide", -1));
  outRoom.hostDeviceType = static_cast<int>(ReadFsInt(fields, "hostDeviceType", 0));
  outRoom.hostControllers = ReadFsStr(fields, "hostControllers", "0:-1");
  outRoom.hostLoungeReady = ReadFsBool(fields, "hostLoungeReady", false);
  outRoom.hostSideReady = ReadFsBool(fields, "hostSideReady", false);
  outRoom.hostTeamReady = ReadFsBool(fields, "hostTeamReady", false);
  outRoom.hostMatchReady = ReadFsBool(fields, "hostMatchReady", false);
  outRoom.hostEndpoint = ReadFsStr(fields, "hostEndpoint");
  outRoom.hostEosPuid = ReadFsStr(fields, "hostEosPuid");
  outRoom.eosLobbyId = ReadFsStr(fields, "eosLobbyId");
  outRoom.hostSdpOffer = ReadFsStr(fields, "hostSdpOffer");
  outRoom.guestUid = ReadFsStr(fields, "guestUid");
  outRoom.guestName = ReadFsStr(fields, "guestName");
  outRoom.guestTeamId = static_cast<int>(ReadFsInt(fields, "guestTeamId", 202));
  outRoom.guestSide = static_cast<int>(ReadFsInt(fields, "guestSide", 1));
  outRoom.guestDeviceType = static_cast<int>(ReadFsInt(fields, "guestDeviceType", 0));
  outRoom.guestControllers = ReadFsStr(fields, "guestControllers", "0:1");
  outRoom.guestLoungeReady = ReadFsBool(fields, "guestLoungeReady", false);
  outRoom.guestSideReady = ReadFsBool(fields, "guestSideReady", false);
  outRoom.guestTeamReady = ReadFsBool(fields, "guestTeamReady", false);
  outRoom.guestMatchReady = ReadFsBool(fields, "guestMatchReady", false);
  outRoom.guestEndpoint = ReadFsStr(fields, "guestEndpoint");
  outRoom.guestEosPuid = ReadFsStr(fields, "guestEosPuid");
  outRoom.guestSdpAnswer = ReadFsStr(fields, "guestSdpAnswer");
  outRoom.status = ReadFsStr(fields, "status", "waiting");
  outRoom.createdAtMs = ReadFsInt(fields, "createdAt", 0);
  outRoom.updatedAtMs = ReadFsInt(fields, "updatedAt", 0);
  outRoom.hostHeartbeatMs = ReadFsInt(fields, "hostHeartbeatMs", 0);
  outRoom.guestHeartbeatMs = ReadFsInt(fields, "guestHeartbeatMs", 0);
  outRoom.matchDurationTenths = static_cast<int>(ReadFsInt(fields, "matchDurationTenths", 100));
  outRoom.matchDifficultyTenths = static_cast<int>(ReadFsInt(fields, "matchDifficultyTenths", 50));
  outRoom.matchStadium = static_cast<int>(ReadFsInt(fields, "matchStadium", 0));
  outRoom.matchBall = static_cast<int>(ReadFsInt(fields, "matchBall", 0));
  outRoom.matchTimeOfDay = static_cast<int>(ReadFsInt(fields, "matchTimeOfDay", 0));
  outRoom.matchWeather = static_cast<int>(ReadFsInt(fields, "matchWeather", 0));
  outRoom.homeKit = static_cast<int>(ReadFsInt(fields, "homeKit", 1));
  outRoom.awayKit = static_cast<int>(ReadFsInt(fields, "awayKit", 0));
  outRoom.savedScoreHome = static_cast<int>(ReadFsInt(fields, "savedScoreHome", 0));
  outRoom.savedScoreAway = static_cast<int>(ReadFsInt(fields, "savedScoreAway", 0));
  outRoom.savedMatchTimeMs = ReadFsInt(fields, "savedMatchTimeMs", 0);
  outRoom.savedMatchPhase = static_cast<int>(ReadFsInt(fields, "savedMatchPhase", 0));
  return !outRoom.roomId.empty() && !outRoom.roomKey.empty();
}

std::string UpperAscii(std::string s) {
  for (char& c : s) {
    c = static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
  }
  return s;
}

}  // namespace

FirebaseClient::FirebaseClient(const OnlineConfig& config) : config_(config) {}

std::string FirebaseClient::FirestoreBaseUrl() const {
  return "https://firestore.googleapis.com/v1/projects/" + config_.firebaseProjectId +
         "/databases/(default)/documents";
}

bool FirebaseClient::WriteUserDoc(const OnlineUser& user, bool createMode, int64_t createdAtMs,
                                  std::string& outError) {
  const int64_t now = CurrentEpochMs();
  JsonValue fields = JsonValue::MakeObject();
  fields.objectVal["username"] = FsStr(user.username);
  fields.objectVal["usernameLower"] = FsStr(NormalizeUsername(user.username));
  fields.objectVal["accountType"] = FsStr(user.accountType);
  fields.objectVal["createdAt"] = FsInt(createMode ? now : createdAtMs);
  fields.objectVal["lastLoginAt"] = FsInt(now);
  fields.objectVal["wins"] = FsInt(user.wins);
  fields.objectVal["losses"] = FsInt(user.losses);
  fields.objectVal["draws"] = FsInt(user.draws);
  fields.objectVal["elo"] = FsInt(user.elo);

  JsonValue doc = JsonValue::MakeObject();
  doc.objectVal["fields"] = std::move(fields);

  const std::string url = FirestoreBaseUrl() + "/users/" + user.uid;
  std::string resp;
  int code = 0;
  if (!HttpRequest("PATCH", url, SerializeJson(doc), user.idToken, resp, code, outError)) {
    return false;
  }
  if (code < 200 || code >= 300) {
    outError = ExtractFirebaseError(resp, code);
    return false;
  }
  return true;
}

bool FirebaseClient::FetchUserDoc(OnlineUser& inOutUser, std::string& outError) {
  const std::string url = FirestoreBaseUrl() + "/users/" + inOutUser.uid;
  std::string resp;
  int code = 0;
  if (!HttpRequest("GET", url, "", inOutUser.idToken, resp, code, outError)) {
    return false;
  }
  if (code == 404) {
    inOutUser.accountType = "member";
    return WriteUserDoc(inOutUser, true, CurrentEpochMs(), outError);
  }
  if (code < 200 || code >= 300) {
    outError = ExtractFirebaseError(resp, code);
    return false;
  }
  JsonValue doc;
  if (!ParseJson(resp, doc)) {
    outError = "Kullanici profili okunamadi";
    return false;
  }
  const JsonValue* fields = doc.Get("fields");
  const std::string storedName = ReadFsStr(fields, "username");
  if (!storedName.empty())
    inOutUser.username = storedName;
  inOutUser.accountType = ReadFsStr(fields, "accountType", "member");
  inOutUser.wins = static_cast<int>(ReadFsInt(fields, "wins", 0));
  inOutUser.losses = static_cast<int>(ReadFsInt(fields, "losses", 0));
  inOutUser.draws = static_cast<int>(ReadFsInt(fields, "draws", 0));
  inOutUser.elo = static_cast<int>(ReadFsInt(fields, "elo", 1000));
  const int64_t createdAt = ReadFsInt(fields, "createdAt", CurrentEpochMs());
  return WriteUserDoc(inOutUser, false, createdAt, outError);
}

bool FirebaseClient::SignInGuest(const std::string& desiredName, OnlineUser& outUser,
                                 std::string& outError) {
  if (!config_.HasFirebaseConfig()) {
    outError = "Firebase yapilandirmasi bulunamadi.";
    return false;
  }

  JsonValue req = JsonValue::MakeObject();
  req.objectVal["returnSecureToken"] = JsonValue::MakeBool(true);
  const std::string url =
      "https://identitytoolkit.googleapis.com/v1/accounts:signUp?key=" + config_.firebaseApiKey;

  std::string resp;
  int code = 0;
  if (!HttpRequest("POST", url, SerializeJson(req), "", resp, code, outError)) {
    return false;
  }
  if (code < 200 || code >= 300) {
    outError = ExtractFirebaseError(resp, code);
    return false;
  }

  JsonValue json;
  if (!ParseJson(resp, json)) {
    outError = "Firebase yaniti cozumlenemedi.";
    return false;
  }

  outUser = OnlineUser{};
  outUser.uid = json.GetString("localId");
  outUser.idToken = json.GetString("idToken");
  outUser.refreshToken = json.GetString("refreshToken");
  outUser.accountType = "guest";

  std::string nick = desiredName;
  while (!nick.empty() && nick.front() == ' ')
    nick.erase(nick.begin());
  while (!nick.empty() && nick.back() == ' ')
    nick.pop_back();
  if (nick.empty()) {
    const std::string suffix = outUser.uid.size() >= 4
                                   ? outUser.uid.substr(0, 4)
                                   : "0001";
    nick = "Misafir_" + UpperAscii(suffix);
  }
  if (nick.size() > 24) {
    nick.resize(24);
  }
  outUser.username = nick;
  outUser.signedIn = true;

  if (!WriteUserDoc(outUser, true, CurrentEpochMs(), outError)) {
    outUser.signedIn = false;
    return false;
  }
  return true;
}

bool FirebaseClient::RegisterMember(const std::string& username, const std::string& password,
                                    OnlineUser& outUser, std::string& outError) {
  if (!config_.HasFirebaseConfig()) {
    outError = "Firebase yapilandirmasi bulunamadi.";
    return false;
  }
  if (!IsValidMemberUsername(username)) {
    outError = "Kullanici adi 3-24 karakter olmali (a-z, 0-9, _ . -).";
    return false;
  }
  if (password.size() < 6) {
    outError = "Sifre en az 6 karakter olmalidir.";
    return false;
  }

  const std::string email = UsernameToFirebaseEmail(username);
  JsonValue req = JsonValue::MakeObject();
  req.objectVal["email"] = JsonValue::MakeString(email);
  req.objectVal["password"] = JsonValue::MakeString(password);
  req.objectVal["returnSecureToken"] = JsonValue::MakeBool(true);

  const std::string url =
      "https://identitytoolkit.googleapis.com/v1/accounts:signUp?key=" + config_.firebaseApiKey;

  std::string resp;
  int code = 0;
  if (!HttpRequest("POST", url, SerializeJson(req), "", resp, code, outError)) {
    return false;
  }
  if (code < 200 || code >= 300) {
    outError = ExtractFirebaseError(resp, code);
    return false;
  }

  JsonValue json;
  if (!ParseJson(resp, json)) {
    outError = "Firebase kayit yaniti cozumlenemedi.";
    return false;
  }

  outUser = OnlineUser{};
  outUser.uid = json.GetString("localId");
  outUser.idToken = json.GetString("idToken");
  outUser.refreshToken = json.GetString("refreshToken");
  outUser.username = username;
  outUser.accountType = "member";
  outUser.signedIn = true;

  // Claim username in usernames/{lower}
  const std::string lower = NormalizeUsername(username);
  JsonValue uFields = JsonValue::MakeObject();
  uFields.objectVal["uid"] = FsStr(outUser.uid);
  uFields.objectVal["username"] = FsStr(username);
  uFields.objectVal["createdAt"] = FsInt(CurrentEpochMs());
  JsonValue uDoc = JsonValue::MakeObject();
  uDoc.objectVal["fields"] = std::move(uFields);

  std::string uResp;
  int uCode = 0;
  const std::string uUrl = FirestoreBaseUrl() + "/usernames?documentId=" + lower;
  if (!HttpRequest("POST", uUrl, SerializeJson(uDoc), outUser.idToken, uResp, uCode, outError) ||
      uCode < 200 || uCode >= 300) {
    if (outError.empty()) {
      outError = ExtractFirebaseError(uResp, uCode);
    }
    outUser.signedIn = false;
    return false;
  }

  if (!WriteUserDoc(outUser, true, CurrentEpochMs(), outError)) {
    outUser.signedIn = false;
    return false;
  }
  return true;
}

bool FirebaseClient::LoginMember(const std::string& username, const std::string& password,
                                 OnlineUser& outUser, std::string& outError) {
  if (!config_.HasFirebaseConfig()) {
    outError = "Firebase yapilandirmasi bulunamadi.";
    return false;
  }
  if (!IsValidMemberUsername(username) || password.empty()) {
    outError = "Gecerli bir kullanici adi ve sifre girin.";
    return false;
  }

  const std::string email = UsernameToFirebaseEmail(username);
  JsonValue req = JsonValue::MakeObject();
  req.objectVal["email"] = JsonValue::MakeString(email);
  req.objectVal["password"] = JsonValue::MakeString(password);
  req.objectVal["returnSecureToken"] = JsonValue::MakeBool(true);

  const std::string url =
      "https://identitytoolkit.googleapis.com/v1/accounts:signInWithPassword?key=" +
      config_.firebaseApiKey;

  std::string resp;
  int code = 0;
  if (!HttpRequest("POST", url, SerializeJson(req), "", resp, code, outError)) {
    return false;
  }
  if (code < 200 || code >= 300) {
    outError = ExtractFirebaseError(resp, code);
    return false;
  }

  JsonValue json;
  if (!ParseJson(resp, json)) {
    outError = "Firebase giris yaniti cozumlenemedi.";
    return false;
  }

  outUser = OnlineUser{};
  outUser.uid = json.GetString("localId");
  outUser.idToken = json.GetString("idToken");
  outUser.refreshToken = json.GetString("refreshToken");
  outUser.username = username;
  outUser.accountType = "member";
  outUser.signedIn = true;

  if (!FetchUserDoc(outUser, outError)) {
    outUser.signedIn = false;
    return false;
  }
  return true;
}

bool FirebaseClient::CreateRoom(const OnlineUser& user, const std::string& roomName,
                                const std::string& password, int hostTeamId,
                                const std::string& hostEndpoint, const std::string& hostEosPuid,
                                const std::string& eosLobbyId, OnlineRoom& outRoom,
                                std::string& outError, const std::string& hostSdpOffer) {
  if (!user.signedIn) {
    outError = "Oda kurmak icin giris yapmalisiniz.";
    return false;
  }

  std::string cleanName = roomName;
  while (!cleanName.empty() && cleanName.front() == ' ')
    cleanName.erase(cleanName.begin());
  while (!cleanName.empty() && cleanName.back() == ' ')
    cleanName.pop_back();
  if (cleanName.empty()) {
    cleanName = user.username + " Odasi";
  }
  if (cleanName.size() > 48) {
    cleanName.resize(48);
  }

  const int64_t now = CurrentEpochMs();
  const std::string key = GenerateRoomKey();

  outRoom = OnlineRoom{};
  outRoom.roomId = key + "_" + std::to_string(now);
  outRoom.roomKey = key;
  outRoom.roomName = cleanName;
  outRoom.version = kOnlineGameVersion;
  outRoom.hasPassword = !password.empty();
  outRoom.passwordHash = HashRoomPassword(key, password);
  outRoom.hostUid = user.uid;
  outRoom.hostName = user.username;
  outRoom.hostTeamId = hostTeamId;
  outRoom.hostSide = -1;
  outRoom.hostDeviceType = 0;
  outRoom.hostControllers = "0:-1";
  outRoom.hostLoungeReady = false;
  outRoom.hostSideReady = false;
  outRoom.hostTeamReady = false;
  outRoom.hostMatchReady = false;
  outRoom.hostEndpoint = hostEndpoint;
  outRoom.hostEosPuid = hostEosPuid;
  outRoom.eosLobbyId = eosLobbyId;
  outRoom.hostSdpOffer = hostSdpOffer;
  outRoom.guestUid = "";
  outRoom.guestName = "";
  outRoom.guestTeamId = (hostTeamId == 201) ? 202 : 201;
  outRoom.guestSide = 1;
  outRoom.guestDeviceType = 0;
  outRoom.guestControllers = "0:1";
  outRoom.guestLoungeReady = false;
  outRoom.guestSideReady = false;
  outRoom.guestTeamReady = false;
  outRoom.guestMatchReady = false;
  outRoom.status = "waiting";
  outRoom.createdAtMs = now;
  outRoom.updatedAtMs = now;
  outRoom.hostHeartbeatMs = now;
  outRoom.guestHeartbeatMs = 0;

  const std::string url = FirestoreBaseUrl() + "/rooms?documentId=" + outRoom.roomId;
  std::string resp;
  int code = 0;
  if (!HttpRequest("POST", url, SerializeJson(RoomToFieldsJson(outRoom)), user.idToken, resp, code,
                   outError)) {
    return false;
  }
  if (code < 200 || code >= 300) {
    outError = ExtractFirebaseError(resp, code);
    return false;
  }
  return true;
}

bool FirebaseClient::ListRooms(const OnlineUser& user, std::vector<OnlineRoom>& outRooms,
                               std::string& outError) {
  outRooms.clear();
  if (!user.signedIn) {
    outError = "Oda listesi icin giris yapin.";
    return false;
  }

  const std::string queryUrl = FirestoreBaseUrl() + ":runQuery";
  const std::string queryBody =
      R"({"structuredQuery":{"from":[{"collectionId":"rooms"}],"orderBy":[{"field":{"fieldPath":"createdAt"},"direction":"DESCENDING"}],"limit":50}})";
  std::string resp;
  int code = 0;
  bool usedQuery = HttpRequest("POST", queryUrl, queryBody, user.idToken, resp, code, outError) &&
                   code >= 200 && code < 300;
  if (!usedQuery) {
    const std::string url = FirestoreBaseUrl() + "/rooms?pageSize=200";
    if (!HttpRequest("GET", url, "", user.idToken, resp, code, outError)) {
      return false;
    }
    if (code < 200 || code >= 300) {
      outError = ExtractFirebaseError(resp, code);
      return false;
    }
  }

  JsonValue root;
  if (!ParseJson(resp, root)) {
    outError = "Oda listesi okunamadi.";
    return false;
  }

  const int64_t now = CurrentEpochMs();
  constexpr int64_t kRoomStaleMs = 15 * 60 * 1000;
  constexpr int64_t kHostDeadMs = 30 * 1000;
  constexpr int64_t kGuestDeadLobbyMs = 15 * 1000;
  constexpr int64_t kGuestDeadMatchMs = 45 * 1000;

  auto handleDoc = [&](const JsonValue& doc) {
    OnlineRoom r;
    if (!FieldsJsonToRoom(doc, r))
      return;
    if (r.status == "closed")
      return;
    if (r.updatedAtMs > 0 && (now - r.updatedAtMs) > kRoomStaleMs)
      return;
    const int64_t gDead = (r.status == "in_match") ? kGuestDeadMatchMs : kGuestDeadLobbyMs;
    if (!r.guestUid.empty() && r.guestHeartbeatMs > 0 && (now - r.guestHeartbeatMs) > gDead) {
      r.guestUid.clear();
      r.guestName.clear();
    }
    if (r.status != "in_match" && r.hostHeartbeatMs > 0 && (now - r.hostHeartbeatMs) > kHostDeadMs &&
        r.guestUid.empty()) {
      return;
    }
    outRooms.push_back(std::move(r));
  };

  if (usedQuery && root.IsArray()) {
    for (const auto& entry : root.arrayVal) {
      const JsonValue* doc = entry.Get("document");
      if (doc)
        handleDoc(*doc);
    }
  } else {
    const JsonValue* docs = root.Get("documents");
    if (docs && docs->IsArray()) {
      for (const auto& doc : docs->arrayVal) {
        handleDoc(doc);
      }
    }
  }

  std::sort(outRooms.begin(), outRooms.end(),
            [](const OnlineRoom& a, const OnlineRoom& b) { return a.createdAtMs > b.createdAtMs; });
  return true;
}

bool FirebaseClient::GetRoom(const OnlineUser& user, const std::string& roomId, OnlineRoom& outRoom,
                             std::string& outError) {
  if (!user.signedIn || roomId.empty()) {
    outError = "Oda bilgisi alinamadi.";
    return false;
  }
  const std::string url = FirestoreBaseUrl() + "/rooms/" + roomId;
  std::string resp;
  int code = 0;
  if (!HttpRequest("GET", url, "", user.idToken, resp, code, outError)) {
    return false;
  }
  if (code == 404) {
    outError = "Oda artik mevcut degil.";
    return false;
  }
  if (code < 200 || code >= 300) {
    outError = ExtractFirebaseError(resp, code);
    return false;
  }
  JsonValue doc;
  if (!ParseJson(resp, doc) || !FieldsJsonToRoom(doc, outRoom)) {
    outError = "Oda verisi cozumlenemedi.";
    return false;
  }
  return true;
}

bool FirebaseClient::JoinRoom(const OnlineUser& user, const OnlineRoom& room,
                              const std::string& password, int guestTeamId,
                              const std::string& guestEndpoint, const std::string& guestEosPuid,
                              OnlineRoom& outRoom, std::string& outError,
                              const std::string& guestSdpAnswer) {
  if (!user.signedIn) {
    outError = "Giris yapmalisiniz.";
    return false;
  }

  OnlineRoom latest;
  if (!GetRoom(user, room.roomId, latest, outError)) {
    return false;
  }
  if (!IsVersionCompatible(latest.version)) {
    outError = "Surum uyusmuyor! Oda: v" + latest.version + " / Siz: v" +
               std::string(kOnlineGameVersion);
    return false;
  }
  if (latest.status != "waiting" && latest.status != "in_match") {
    outError = "Bu oda kapatilmis.";
    return false;
  }
  if (latest.hasPassword && !VerifyRoomPassword(latest.roomKey, password, latest.passwordHash)) {
    outError = "Oda sifresi yanlis!";
    return false;
  }

  const int64_t now = CurrentEpochMs();
  const int64_t kGuestDeadMs = (latest.status == "in_match") ? 45 * 1000 : 15 * 1000;
  constexpr int64_t kHostDeadMs = 45 * 1000;
  const bool guestStale =
      !latest.guestUid.empty() && latest.guestHeartbeatMs > 0 && (now - latest.guestHeartbeatMs) > kGuestDeadMs;
  const bool hostStaleTakeover = latest.status == "in_match" && !latest.hostUid.empty() &&
                                 latest.hostUid != user.uid &&
                                 (latest.guestUid.empty() || guestStale) &&
                                 latest.hostHeartbeatMs > 0 &&
                                 (now - latest.hostHeartbeatMs) > kHostDeadMs;

  if (latest.hostUid == user.uid) {
    latest.hostName = user.username;
    latest.hostEndpoint = guestEndpoint;
    latest.hostEosPuid = guestEosPuid;
    latest.hostHeartbeatMs = now;
    latest.updatedAtMs = now;
    if (!UpdateRoom(user, latest, outError)) {
      return false;
    }
  } else if (hostStaleTakeover) {
    // Reclaim abandoned in-progress match as new Host while preserving teams, settings & score.
    latest.hostUid = user.uid;
    latest.hostName = user.username;
    latest.hostEndpoint = guestEndpoint;
    latest.hostEosPuid = guestEosPuid;
    latest.hostControllers = "0:" + std::to_string(latest.hostSide);
    latest.hostHeartbeatMs = now;
    latest.guestUid.clear();
    latest.guestName.clear();
    latest.guestEndpoint.clear();
    latest.guestEosPuid.clear();
    latest.guestSdpAnswer.clear();
    latest.guestHeartbeatMs = 0;
    latest.updatedAtMs = now;
    if (!UpdateRoom(user, latest, outError)) {
      return false;
    }
  } else if (latest.guestUid.empty() || latest.guestUid == user.uid || guestStale) {
    latest.guestUid = user.uid;
    latest.guestName = user.username;
    if (latest.status == "waiting") {
      latest.guestTeamId = guestTeamId;
      latest.guestSide = 1;
      latest.guestControllers = "0:1";
    } else {
      latest.guestSide = (latest.hostSide == -1) ? 1 : -1;
      latest.guestControllers = "0:" + std::to_string(latest.guestSide);
    }
    latest.guestDeviceType = 0;
    latest.guestLoungeReady = false;
    latest.guestSideReady = false;
    latest.guestTeamReady = false;
    latest.guestMatchReady = false;
    latest.guestEndpoint = guestEndpoint;
    latest.guestEosPuid = guestEosPuid;
    latest.guestSdpAnswer = guestSdpAnswer;
    latest.guestHeartbeatMs = now;
    latest.updatedAtMs = now;

    if (!UpdateRoom(user, latest, outError)) {
      return false;
    }
  } else if (!latest.guestUid.empty() && latest.guestUid != user.uid) {
    outError = "Oda dolu (2/2).";
    return false;
  }
  outRoom = std::move(latest);
  return true;
}

bool FirebaseClient::JoinRoomByKey(const OnlineUser& user, const std::string& roomKey,
                                   const std::string& password, int guestTeamId,
                                   const std::string& guestEndpoint,
                                   const std::string& guestEosPuid, OnlineRoom& outRoom,
                                   std::string& outError, const std::string& guestSdpAnswer) {
  std::string needle = UpperAscii(roomKey);
  while (!needle.empty() && needle.front() == ' ')
    needle.erase(needle.begin());
  while (!needle.empty() && needle.back() == ' ')
    needle.pop_back();
  if (needle.empty()) {
    outError = "Lutfen gecerli bir Oda Key girin.";
    return false;
  }

  std::vector<OnlineRoom> rooms;
  if (!ListRooms(user, rooms, outError)) {
    return false;
  }
  for (const auto& r : rooms) {
    if (UpperAscii(r.roomKey) == needle) {
      return JoinRoom(user, r, password, guestTeamId, guestEndpoint, guestEosPuid, outRoom,
                      outError, guestSdpAnswer);
    }
  }
  outError = "Bu Oda Key ile acik oda bulunamadi: " + needle;
  return false;
}

bool FirebaseClient::UpdateRoom(const OnlineUser& user, const OnlineRoom& room,
                                std::string& outError) {
  if (!user.signedIn || room.roomId.empty()) {
    outError = "Oda guncellenemedi.";
    return false;
  }
  const std::string url = FirestoreBaseUrl() + "/rooms/" + room.roomId;
  std::string resp;
  int code = 0;
  if (!HttpRequest("PATCH", url, SerializeJson(RoomToFieldsJson(room)), user.idToken, resp, code,
                   outError)) {
    return false;
  }
  if (code < 200 || code >= 300) {
    outError = ExtractFirebaseError(resp, code);
    return false;
  }
  return true;
}

bool FirebaseClient::DeleteRoom(const OnlineUser& user, const std::string& roomId,
                                std::string& outError) {
  if (!user.signedIn || roomId.empty()) {
    return false;
  }
  const std::string url = FirestoreBaseUrl() + "/rooms/" + roomId;
  std::string resp;
  int code = 0;
  if (!HttpRequest("DELETE", url, "", user.idToken, resp, code, outError)) {
    return false;
  }
  return code >= 200 && code < 300;
}

bool FirebaseClient::RecordMatchResult(OnlineUser& inOutUser, bool isWin, bool isDraw,
                                       std::string& outError) {
  if (!inOutUser.signedIn || inOutUser.uid.empty()) {
    outError = "Oturum acik degil";
    return false;
  }
  if (isWin) {
    inOutUser.wins++;
    inOutUser.elo += 25;
  } else if (isDraw) {
    inOutUser.draws++;
    inOutUser.elo += 5;
  } else {
    inOutUser.losses++;
    inOutUser.elo = std::max(100, inOutUser.elo - 18);
  }
  return WriteUserDoc(inOutUser, false, CurrentEpochMs(), outError);
}

bool FirebaseClient::FetchLeaderboard(const OnlineUser& user,
                                      std::vector<LeaderboardEntry>& outEntries, int limit,
                                      std::string& outError) {
  outEntries.clear();
  if (!user.signedIn) {
    outError = "Oturum acik degil";
    return false;
  }
  const std::string url = FirestoreBaseUrl() + "/users?pageSize=50";
  std::string resp;
  int code = 0;
  if (!HttpRequest("GET", url, "", user.idToken, resp, code, outError)) {
    return false;
  }
  if (code < 200 || code >= 300) {
    outError = ExtractFirebaseError(resp, code);
    return false;
  }
  JsonValue root;
  if (!ParseJson(resp, root)) {
    outError = "Siralama verisi okunamadi";
    return false;
  }
  const JsonValue* docs = root.Get("documents");
  if (docs && docs->type == JsonValue::Type::Array) {
    for (const auto& d : docs->arrayVal) {
      const JsonValue* fields = d.Get("fields");
      if (!fields)
        continue;
      LeaderboardEntry e;
      e.username = ReadFsStr(fields, "username", "Player");
      e.elo = static_cast<int>(ReadFsInt(fields, "elo", 1000));
      e.wins = static_cast<int>(ReadFsInt(fields, "wins", 0));
      e.losses = static_cast<int>(ReadFsInt(fields, "losses", 0));
      e.draws = static_cast<int>(ReadFsInt(fields, "draws", 0));
      outEntries.push_back(std::move(e));
    }
  }
  std::sort(outEntries.begin(), outEntries.end(),
            [](const LeaderboardEntry& a, const LeaderboardEntry& b) {
              if (a.elo != b.elo)
                return a.elo > b.elo;
              return a.wins > b.wins;
            });
  if (limit > 0 && static_cast<int>(outEntries.size()) > limit) {
    outEntries.resize(static_cast<size_t>(limit));
  }
  return true;
}

}  // namespace online
