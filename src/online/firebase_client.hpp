#ifndef _HPP_ONLINE_FIREBASE_CLIENT
#define _HPP_ONLINE_FIREBASE_CLIENT

#include <string>
#include <vector>

#include "online_types.hpp"

namespace online {

class FirebaseClient {
public:
  explicit FirebaseClient(const OnlineConfig& config);

  bool SignInGuest(const std::string& desiredName, OnlineUser& outUser, std::string& outError);
  bool RegisterMember(const std::string& username, const std::string& password, OnlineUser& outUser,
                      std::string& outError);
  bool LoginMember(const std::string& username, const std::string& password, OnlineUser& outUser,
                   std::string& outError);

  bool CreateRoom(const OnlineUser& user, const std::string& roomName, const std::string& password,
                  int hostTeamId, const std::string& hostEndpoint, const std::string& hostEosPuid,
                  const std::string& eosLobbyId, OnlineRoom& outRoom, std::string& outError,
                  const std::string& hostSdpOffer = "");
  bool ListRooms(const OnlineUser& user, std::vector<OnlineRoom>& outRooms, std::string& outError);
  bool GetRoom(const OnlineUser& user, const std::string& roomId, OnlineRoom& outRoom,
               std::string& outError);
  bool JoinRoom(const OnlineUser& user, const OnlineRoom& room, const std::string& password,
                int guestTeamId, const std::string& guestEndpoint, const std::string& guestEosPuid,
                OnlineRoom& outRoom, std::string& outError,
                const std::string& guestSdpAnswer = "");
  bool JoinRoomByKey(const OnlineUser& user, const std::string& roomKey, const std::string& password,
                     int guestTeamId, const std::string& guestEndpoint,
                     const std::string& guestEosPuid, OnlineRoom& outRoom, std::string& outError,
                     const std::string& guestSdpAnswer = "");
  bool UpdateRoom(const OnlineUser& user, const OnlineRoom& room, std::string& outError);
  bool DeleteRoom(const OnlineUser& user, const std::string& roomId, std::string& outError);

  bool RecordMatchResult(OnlineUser& inOutUser, bool isWin, bool isDraw, std::string& outError);
  bool FetchLeaderboard(const OnlineUser& user, std::vector<LeaderboardEntry>& outEntries,
                        int limit, std::string& outError);

private:
  OnlineConfig config_;

  std::string FirestoreBaseUrl() const;
  bool WriteUserDoc(const OnlineUser& user, bool createMode, int64_t createdAtMs,
                    std::string& outError);
  bool FetchUserDoc(OnlineUser& inOutUser, std::string& outError);
};

}  // namespace online

#endif
