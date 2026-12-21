// The PS3 build is a CoopNet client only. The common code still names the server's methods
// behind `if (gServer)`, so they need to exist; gServer stays null and none of them runs.
// Replaces CoopNet's server.cpp, which needs std::thread.
#include "server.hpp"

Server* gServer = NULL;

bool Server::Begin(uint32_t) { return false; }
void Server::Receive() {}
void Server::Update() {}
Connection* Server::ConnectionGet(uint64_t) { return nullptr; }
Lobby* Server::LobbyGet(uint64_t) { return nullptr; }
void Server::LobbyListGet(Connection&, std::string, std::string) {}
void Server::OnLobbyJoin(Lobby*, Connection*) {}
void Server::OnLobbyLeave(Lobby*, Connection*) {}
void Server::OnLobbyDestroy(Lobby*) {}
void Server::LobbyCreate(Connection*, std::string&, std::string&, std::string&, std::string&, uint16_t, std::string&, std::string&) {}
void Server::LobbyUpdate(Connection*, uint64_t, std::string&, std::string&, std::string&, std::string&, std::string&) {}
int Server::PlayerCount() { return 0; }
int Server::LobbyCount() { return 0; }
void Server::QueueDisconnect(uint64_t, bool) {}
void Server::RefreshBans() {}
void Server::ReputationIncrease(uint64_t) {}
void Server::ReputationDecrease(uint64_t) {}
int32_t Server::ReputationGet(uint64_t) { return 0; }
