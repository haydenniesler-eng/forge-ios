#pragma once
#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <winsock2.h>
#include <ws2tcpip.h>
#endif

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <map>
#include <string>
#include <vector>
#include <glm/glm.hpp>

#include "engine/Animation.h"
#include "engine/Character.h"
#include "engine/Physics.h"
#include "engine/Scene.h"
#include "engine/Water.h"

namespace player_net {

enum class NetMode { Offline, Hosting, Connected, Client };

struct AvatarStyle {
    glm::vec3 skin{0.92f, 0.75f, 0.62f};
    glm::vec3 shirt{0.20f, 0.45f, 0.85f};
    glm::vec3 pants{0.18f, 0.22f, 0.30f};
    float r = 0.2f, g = 0.6f, b = 1.0f;
    std::string label;
    std::string name;
};

struct RemotePlayer {
    uint32_t id = 0;
    std::string name;
    float x = 0.0f, y = 0.0f, z = 0.0f;
    float yaw = 0.0f;
    float tx = 0.0f, ty = 0.0f, tz = 0.0f;
    float tyaw = 0.0f;
    float animTime = 0.0f;
    bool hasState = false;
    bool inWater = false;
    float speed = 0.0f;
    engine::EntityId entityId = engine::kNoEntity;
    AvatarStyle avatar;
    AvatarStyle style;
};

struct ChatMessage {
    std::string sender;
    std::string text;
};

struct ClientState {
    bool connected = false;
    bool hosting = false;
    std::string status;
};

namespace detail {

enum MsgType : uint8_t {
    kMsgHello     = 1, // client -> host: name, skin/shirt/pants
    kMsgWelcome   = 2, // host -> client: assignedPeerId, sceneJson
    kMsgState     = 3, // bidirectional: peerId, x, y, z, yaw, speed, inWater
    kMsgChat      = 4, // bidirectional: sender, text
    kMsgPeerJoin     = 5, // host -> clients: peerId, name, skin/shirt/pants
    kMsgPeerLeave    = 6, // host -> clients: peerId
    kMsgWorldState   = 7, // host -> clients: waterTime, count, [entityId, pos, rot, scale, vel]
    kMsgWaterImpulse = 8, // bidirectional: count, [x, z, radius, strength]
};

inline void appendU8(std::vector<uint8_t>& buf, uint8_t v) { buf.push_back(v); }
inline void appendU32(std::vector<uint8_t>& buf, uint32_t v) {
    buf.push_back((uint8_t)(v & 0xFF));
    buf.push_back((uint8_t)((v >> 8) & 0xFF));
    buf.push_back((uint8_t)((v >> 16) & 0xFF));
    buf.push_back((uint8_t)((v >> 24) & 0xFF));
}
inline void appendF32(std::vector<uint8_t>& buf, float v) {
    uint32_t u = 0;
    std::memcpy(&u, &v, 4);
    appendU32(buf, u);
}
inline void appendStr(std::vector<uint8_t>& buf, const std::string& s) {
    appendU32(buf, (uint32_t)s.size());
    buf.insert(buf.end(), s.begin(), s.end());
}
inline void appendAvatar(std::vector<uint8_t>& buf, const AvatarStyle& a) {
    appendStr(buf, a.name);
    appendF32(buf, a.skin.x); appendF32(buf, a.skin.y); appendF32(buf, a.skin.z);
    appendF32(buf, a.shirt.x); appendF32(buf, a.shirt.y); appendF32(buf, a.shirt.z);
    appendF32(buf, a.pants.x); appendF32(buf, a.pants.y); appendF32(buf, a.pants.z);
}

inline bool readU32(const uint8_t* data, size_t len, size_t& off, uint32_t& out) {
    if (off + 4 > len) return false;
    out = (uint32_t)data[off]
        | ((uint32_t)data[off + 1] << 8)
        | ((uint32_t)data[off + 2] << 16)
        | ((uint32_t)data[off + 3] << 24);
    off += 4;
    return true;
}
inline bool readU8(const uint8_t* data, size_t len, size_t& off, uint8_t& out) {
    if (off + 1 > len) return false;
    out = data[off++];
    return true;
}
inline bool readF32(const uint8_t* data, size_t len, size_t& off, float& out) {
    uint32_t u = 0;
    if (!readU32(data, len, off, u)) return false;
    std::memcpy(&out, &u, 4);
    return true;
}
inline bool readStr(const uint8_t* data, size_t len, size_t& off, std::string& out) {
    uint32_t n = 0;
    if (!readU32(data, len, off, n)) return false;
    if (off + n > len) return false;
    out.assign((const char*)(data + off), n);
    off += n;
    return true;
}
inline bool readAvatar(const uint8_t* data, size_t len, size_t& off, AvatarStyle& a) {
    if (!readStr(data, len, off, a.name)) return false;
    if (!readF32(data, len, off, a.skin.x) || !readF32(data, len, off, a.skin.y) || !readF32(data, len, off, a.skin.z)) return false;
    if (!readF32(data, len, off, a.shirt.x) || !readF32(data, len, off, a.shirt.y) || !readF32(data, len, off, a.shirt.z)) return false;
    if (!readF32(data, len, off, a.pants.x) || !readF32(data, len, off, a.pants.y) || !readF32(data, len, off, a.pants.z)) return false;
    return true;
}

inline std::vector<uint8_t> framePacket(uint8_t type, const std::vector<uint8_t>& payload) {
    std::vector<uint8_t> pkt;
    pkt.reserve(5 + payload.size());
    appendU32(pkt, (uint32_t)(1 + payload.size()));
    appendU8(pkt, type);
    pkt.insert(pkt.end(), payload.begin(), payload.end());
    return pkt;
}

} // namespace detail

class MultiplayerSession {
public:
    NetMode netMode = NetMode::Offline;
    bool connected = false;
    bool hosting = false;
    bool downloadingScene = false;
    float progress = 0.0f;
    std::string status = "Offline";
    std::string sceneJson;
    std::vector<ChatMessage> messages;
    std::map<uint32_t, RemotePlayer> players;

    MultiplayerSession() {
#ifdef _WIN32
        WSADATA wsa{};
        m_wsaOk = (WSAStartup(MAKEWORD(2, 2), &wsa) == 0);
#endif
    }
    ~MultiplayerSession() {
        disconnect();
#ifdef _WIN32
        if (m_wsaOk) {
            WSACleanup();
            m_wsaOk = false;
        }
#endif
    }

    MultiplayerSession(const MultiplayerSession&) = delete;
    MultiplayerSession& operator=(const MultiplayerSession&) = delete;

    NetMode mode() const { return netMode; }
    bool isHosting() const { return hosting; }
    bool isConnected() const { return connected; }
    bool isDownloadingScene() const { return downloadingScene; }
    float downloadProgress() const { return progress; }
    std::string statusText() const { return status; }
    std::string downloadedSceneJson() const { return sceneJson; }
    const std::vector<ChatMessage>& chatHistory() const { return messages; }
    uint16_t port() const { return m_port; }

    static std::string detectLocalIp() {
#ifdef _WIN32
        char host[256]{};
        if (gethostname(host, sizeof(host)) == 0) {
            addrinfo hints{};
            hints.ai_family = AF_INET;
            hints.ai_socktype = SOCK_STREAM;
            addrinfo* res = nullptr;
            if (getaddrinfo(host, nullptr, &hints, &res) == 0) {
                std::string best = "127.0.0.1";
                for (addrinfo* p = res; p; p = p->ai_next) {
                    auto* sa = reinterpret_cast<sockaddr_in*>(p->ai_addr);
                    char ip[64]{};
                    if (inet_ntop(AF_INET, &sa->sin_addr, ip, sizeof(ip))) {
                        std::string s(ip);
                        if (s.rfind("127.", 0) != 0) { best = s; break; }
                    }
                }
                freeaddrinfo(res);
                return best;
            }
        }
#endif
        return "127.0.0.1";
    }

    bool startHost(uint16_t p = 7777) {
        AvatarStyle st;
        st.name = "Host";
        return startHost(p, st, "Host", "");
    }

    bool startHost(uint16_t p, const AvatarStyle& localStyle, const std::string& hostName, const std::string& hostSceneJson) {
        disconnect();
#ifdef _WIN32
        if (!m_wsaOk) { status = "Winsock failed"; return false; }
        SOCKET s = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
        if (s == INVALID_SOCKET) { status = "Socket create failed"; return false; }
        u_long nb = 1;
        ioctlsocket(s, FIONBIO, &nb);
        int opt = 1;
        setsockopt(s, SOL_SOCKET, SO_REUSEADDR, reinterpret_cast<const char*>(&opt), sizeof(opt));

        sockaddr_in addr{};
        addr.sin_family = AF_INET;
        addr.sin_addr.s_addr = INADDR_ANY;
        addr.sin_port = htons(p ? p : 7777);
        if (bind(s, reinterpret_cast<sockaddr*>(&addr), sizeof(addr)) == SOCKET_ERROR) {
            closesocket(s);
            status = "Port " + std::to_string(p ? p : 7777) + " is already in use";
            return false;
        }
        if (listen(s, 16) == SOCKET_ERROR) {
            closesocket(s);
            status = "Listen failed";
            return false;
        }
        m_listenSock = s;
        m_port = p ? p : 7777;
        m_localId = 1;
        m_nextPeerId = 2;
        m_localStyle = localStyle;
        m_localStyle.name = hostName.empty() ? localStyle.name : hostName;
        sceneJson = hostSceneJson;
        netMode = NetMode::Hosting;
        hosting = true;
        connected = true;
        downloadingScene = false;
        progress = 1.0f;
        m_sendTimer = 0.0;
        m_localIp = detectLocalIp();
        status = "Hosting " + m_localIp + ":" + std::to_string(m_port);
        pushSystemMsg("Server started on port " + std::to_string(m_port) + ". Share IP: " + m_localIp);
        return true;
#else
        (void)p; (void)localStyle; (void)hostName; (void)hostSceneJson;
        status = "Multiplayer is Windows-only right now";
        return false;
#endif
    }

    bool connectClient(const std::string& host, uint16_t p = 7777) {
        AvatarStyle st;
        st.name = "Player";
        return connectClient(host, p, st, "Player");
    }

    bool connectClient(const std::string& host, uint16_t p, const AvatarStyle& localStyle, const std::string& playerName) {
        disconnect();
#ifdef _WIN32
        if (!m_wsaOk) { status = "Winsock failed"; return false; }
        addrinfo hints{};
        hints.ai_family = AF_INET;
        hints.ai_socktype = SOCK_STREAM;
        addrinfo* res = nullptr;
        const std::string portStr = std::to_string(p ? p : 7777);
        if (getaddrinfo(host.empty() ? "127.0.0.1" : host.c_str(), portStr.c_str(), &hints, &res) != 0 || !res) {
            status = "Could not resolve host: " + host;
            return false;
        }
        SOCKET s = socket(res->ai_family, res->ai_socktype, res->ai_protocol);
        if (s == INVALID_SOCKET) {
            freeaddrinfo(res);
            status = "Socket create failed";
            return false;
        }
        u_long nb = 1;
        ioctlsocket(s, FIONBIO, &nb);
        int nodelay = 1;
        setsockopt(s, IPPROTO_TCP, TCP_NODELAY, reinterpret_cast<const char*>(&nodelay), sizeof(nodelay));

        int rc = connect(s, res->ai_addr, (int)res->ai_addrlen);
        freeaddrinfo(res);
        if (rc == SOCKET_ERROR) {
            int err = WSAGetLastError();
            if (err != WSAEWOULDBLOCK && err != WSAEINPROGRESS) {
                closesocket(s);
                status = "Failed to connect to " + host + ":" + portStr;
                return false;
            }
        }
        m_clientSock = s;
        m_clientConnecting = (rc == SOCKET_ERROR);
        m_port = p ? p : 7777;
        m_localStyle = localStyle;
        m_localStyle.name = playerName.empty() ? localStyle.name : playerName;
        netMode = NetMode::Client;
        hosting = false;
        connected = false;
        downloadingScene = true;
        progress = 0.05f;
        sceneJson.clear();
        m_sendTimer = 0.0;
        status = "Connecting to " + host + ":" + portStr + "...";
        return true;
#else
        (void)host; (void)p; (void)localStyle; (void)playerName;
        status = "Multiplayer is Windows-only right now";
        return false;
#endif
    }

    void disconnect() {
#ifdef _WIN32
        if (m_listenSock != INVALID_SOCKET) {
            closesocket(m_listenSock);
            m_listenSock = INVALID_SOCKET;
        }
        if (m_clientSock != INVALID_SOCKET) {
            closesocket(m_clientSock);
            m_clientSock = INVALID_SOCKET;
        }
        for (auto& kv : m_peers) {
            if (kv.second.sock != INVALID_SOCKET) closesocket(kv.second.sock);
        }
        m_peers.clear();
#endif
        m_clientConnecting = false;
        m_clientRecv.clear();
        m_clientSend.clear();
        m_worldTargets.clear();
        m_worldSendTimer = 0.0;
        m_hasHostWaterTime = false;
        m_localInWater = false;
        m_remoteImpulses.clear();
        m_pendingDestroyEntities.clear();
        for (auto& kv : players) {
            if (kv.second.entityId != engine::kNoEntity)
                m_pendingDestroyEntities.push_back(kv.second.entityId);
        }
        players.clear();
        netMode = NetMode::Offline;
        connected = false;
        hosting = false;
        downloadingScene = false;
        progress = 0.0f;
        status = "Offline";
    }

    void poll(float dt) {
        (void)dt;
#ifdef _WIN32
        if (netMode == NetMode::Hosting) {
            pollHost();
        } else if (netMode == NetMode::Client) {
            pollClient();
        }
#endif
    }

    void update(engine::Scene& scene, float dt) {
        poll(dt);
        flushDestroyedEntities(scene);
        syncRemoteAvatars(scene, dt);
    }

    void update(engine::Scene& scene, uint64_t localPlayerId, const AvatarStyle& localStyle, double nowSec) {
        const float dt = (m_lastNow > 0.0) ? std::clamp((float)(nowSec - m_lastNow), 0.0f, 0.1f) : 0.016f;
        m_lastNow = nowSec;
        m_localStyle = localStyle;

        poll(dt);
        flushDestroyedEntities(scene);

        // Broadcast local player transform at ~60 Hz with real swim/water flag
        if (netMode != NetMode::Offline && connected && localPlayerId != engine::kNoEntity) {
            if (const engine::Entity* pe = scene.get((engine::EntityId)localPlayerId)) {
                m_sendTimer += dt;
                if (m_sendTimer >= 0.016) {
                    const float dist = glm::length(pe->position - m_lastSentPos);
                    const float speed = (m_sendTimer > 1e-4) ? (dist / (float)m_sendTimer) : 0.f;
                    m_lastSentPos = pe->position;
                    m_sendTimer = 0.0;
                    const float yawRad = glm::radians(pe->rotation.y);
                    sendLocalStateInternal(pe->position.x, pe->position.y, pe->position.z, yawRad, speed, m_localInWater);
                }
            }
        }

        // Host broadcasts authoritative dynamic world/object states at ~40 Hz
        if (netMode == NetMode::Hosting && connected) {
            m_worldSendTimer += dt;
            if (m_worldSendTimer >= 0.025) {
                m_worldSendTimer = 0.0;
                broadcastWorldState(scene);
            }
        }

        // Clients reconcile their instant local physics smoothly with the host's authoritative state
        if (netMode == NetMode::Client && connected) {
            syncWorldObjects(scene, dt);
        }

        syncRemoteAvatars(scene, dt);
    }

    void setLocalInWater(bool inWater) { m_localInWater = inWater; }
    void setSyncedWaterTime(float wt) { m_hostWaterTime = wt; }
    void setPhysicsWorld(engine::PhysicsWorld* pw) { m_physics = pw; }
    bool hasSyncedWaterTime(float& outWt) const {
        if (netMode != NetMode::Client || !m_hasHostWaterTime) return false;
        outWt = m_hostWaterTime;
        return true;
    }
    void sendWaterImpulses(const std::vector<engine::WaterImpulse>& imps) {
        if (imps.empty() || netMode == NetMode::Offline || !connected) return;
#ifdef _WIN32
        const uint32_t n = (uint32_t)std::min<size_t>(imps.size(), 12);
        std::vector<uint8_t> pl;
        detail::appendU32(pl, n);
        for (uint32_t i = 0; i < n; ++i) {
            detail::appendF32(pl, imps[i].x);
            detail::appendF32(pl, imps[i].z);
            detail::appendF32(pl, imps[i].radius);
            detail::appendF32(pl, imps[i].strength);
        }
        const auto pkt = detail::framePacket(detail::kMsgWaterImpulse, pl);
        if (netMode == NetMode::Hosting) broadcastHost(pkt, 0);
        else if (netMode == NetMode::Client) queueSend(m_clientSend, pkt);
#else
        (void)imps;
#endif
    }
    void takeRemoteImpulses(std::vector<engine::WaterImpulse>& out) {
        for (const auto& imp : m_remoteImpulses) {
            if (out.size() >= 16) break;
            out.push_back(imp);
        }
        m_remoteImpulses.clear();
    }

    void sendLocalState(float x, float y, float z, float yaw) {
        sendLocalStateInternal(x, y, z, yaw, 0.f, false);
    }

    void sendChat(const std::string& text) {
        if (text.empty() || netMode == NetMode::Offline) return;
        const std::string sender = m_localStyle.name.empty() ? "Player" : m_localStyle.name;
#ifdef _WIN32
        std::vector<uint8_t> pl;
        detail::appendStr(pl, sender);
        detail::appendStr(pl, text);
        const auto pkt = detail::framePacket(detail::kMsgChat, pl);
        if (netMode == NetMode::Hosting) {
            pushChat(sender, sender + ": " + text);
            broadcastHost(pkt, 0);
        } else if (netMode == NetMode::Client && connected) {
            queueSend(m_clientSend, pkt);
        }
#endif
    }

    std::map<uint32_t, RemotePlayer> remotePlayers() const { return players; }

    // Keep dummy peer helpers compiling for F6/F7 replay
    void clearDummyPeer() {}
    void clearDummyPeer(engine::Scene& scene, uint32_t id) {
        auto it = players.find(id);
        if (it != players.end()) {
            if (it->second.entityId != engine::kNoEntity) scene.destroy(it->second.entityId);
            players.erase(it);
        }
    }
    void setDummyPeer(uint32_t id, const std::string& name, float x, float y, float z, float yaw, const AvatarStyle& st) {
        auto& rp = players[id];
        rp.id = id; rp.name = name; rp.tx = x; rp.ty = y; rp.tz = z; rp.tyaw = yaw;
        rp.x = x; rp.y = y; rp.z = z; rp.yaw = yaw; rp.avatar = st; rp.style = st; rp.hasState = true;
    }
    void setDummyPeer(engine::Scene& scene, uint32_t id, const AvatarStyle& st, const glm::vec3& pos, const glm::vec3& rot, double) {
        setDummyPeer(id, st.name, pos.x, pos.y, pos.z, rot.y, st);
        syncRemoteAvatars(scene, 0.016f);
    }
    void setDummyPeer(engine::Scene& scene, uint32_t id, const AvatarStyle& st, const glm::vec3& pos, const glm::vec3& rot, const glm::vec3& vel, double) {
        auto& rp = players[id];
        rp.id = id; rp.name = st.name; rp.tx = pos.x; rp.ty = pos.y; rp.tz = pos.z; rp.tyaw = rot.y;
        rp.x = pos.x; rp.y = pos.y; rp.z = pos.z; rp.yaw = rot.y;
        rp.speed = glm::length(glm::vec2(vel.x, vel.z));
        rp.avatar = st; rp.style = st; rp.hasState = true;
        syncRemoteAvatars(scene, 0.016f);
    }
    void updateDummyPeer(uint32_t id, float x, float y, float z, float yaw) {
        auto it = players.find(id);
        if (it != players.end()) {
            it->second.tx = x; it->second.ty = y; it->second.tz = z; it->second.tyaw = yaw;
            it->second.x = x; it->second.y = y; it->second.z = z; it->second.yaw = yaw;
            it->second.hasState = true;
        }
    }

private:
#ifdef _WIN32
    struct HostPeer {
        uint32_t id = 0;
        SOCKET sock = INVALID_SOCKET;
        std::vector<uint8_t> recvBuf;
        std::vector<uint8_t> sendBuf;
        bool welcomed = false;
        AvatarStyle style;
    };

    bool m_wsaOk = false;
    SOCKET m_listenSock = INVALID_SOCKET;
    SOCKET m_clientSock = INVALID_SOCKET;
    bool m_clientConnecting = false;
    std::vector<uint8_t> m_clientRecv;
    std::vector<uint8_t> m_clientSend;
    std::map<uint32_t, HostPeer> m_peers;
#endif
    uint16_t m_port = 7777;
    uint32_t m_localId = 0;
    uint32_t m_nextPeerId = 2;
    std::string m_localIp = "127.0.0.1";
    AvatarStyle m_localStyle;
    struct WorldObjState {
        glm::vec3 pos{0.f};
        glm::vec3 rot{0.f};
        glm::vec3 scale{1.f};
        glm::vec3 vel{0.f};
    };

    double m_lastNow = 0.0;
    double m_sendTimer = 0.0;
    double m_worldSendTimer = 0.0;
    bool m_localInWater = false;
    float m_hostWaterTime = 0.f;
    bool m_hasHostWaterTime = false;
    engine::PhysicsWorld* m_physics = nullptr;
    glm::vec3 m_lastSentPos{0.f};
    std::map<uint32_t, WorldObjState> m_worldTargets;
    std::vector<engine::WaterImpulse> m_remoteImpulses;
    std::vector<engine::EntityId> m_pendingDestroyEntities;

    void pushSystemMsg(const std::string& text) {
        messages.push_back({"System", text});
        if (messages.size() > 100) messages.erase(messages.begin());
    }
    void pushChat(const std::string& sender, const std::string& text) {
        messages.push_back({sender, text});
        if (messages.size() > 100) messages.erase(messages.begin());
    }

    void queueSend(std::vector<uint8_t>& buf, const std::vector<uint8_t>& pkt) {
        buf.insert(buf.end(), pkt.begin(), pkt.end());
    }

    void sendLocalStateInternal(float x, float y, float z, float yaw, float speed, bool inWater) {
#ifdef _WIN32
        std::vector<uint8_t> pl;
        detail::appendU32(pl, m_localId);
        detail::appendF32(pl, x);
        detail::appendF32(pl, y);
        detail::appendF32(pl, z);
        detail::appendF32(pl, yaw);
        detail::appendF32(pl, speed);
        detail::appendU8(pl, inWater ? 1 : 0);
        const auto pkt = detail::framePacket(detail::kMsgState, pl);
        if (netMode == NetMode::Hosting) {
            broadcastHost(pkt, 0);
        } else if (netMode == NetMode::Client && connected) {
            queueSend(m_clientSend, pkt);
        }
#else
        (void)x; (void)y; (void)z; (void)yaw; (void)speed; (void)inWater;
#endif
    }

#ifdef _WIN32
    void flushSend(SOCKET s, std::vector<uint8_t>& buf) {
        while (!buf.empty()) {
            int sent = send(s, reinterpret_cast<const char*>(buf.data()), (int)std::min<size_t>(buf.size(), 65536), 0);
            if (sent > 0) {
                buf.erase(buf.begin(), buf.begin() + sent);
            } else if (sent == SOCKET_ERROR) {
                int err = WSAGetLastError();
                if (err == WSAEWOULDBLOCK) break;
                break;
            } else break;
        }
    }

    bool pumpRecv(SOCKET s, std::vector<uint8_t>& buf) {
        uint8_t tmp[16384];
        for (;;) {
            int got = recv(s, reinterpret_cast<char*>(tmp), sizeof(tmp), 0);
            if (got > 0) {
                buf.insert(buf.end(), tmp, tmp + got);
            } else if (got == 0) {
                return false; // graceful disconnect
            } else {
                int err = WSAGetLastError();
                if (err == WSAEWOULDBLOCK) return true;
                return false;
            }
        }
    }

    void broadcastHost(const std::vector<uint8_t>& pkt, uint32_t excludePeer) {
        for (auto& kv : m_peers) {
            if (kv.first == excludePeer || !kv.second.welcomed) continue;
            queueSend(kv.second.sendBuf, pkt);
        }
    }

    void pollHost() {
        // 1. Accept new clients
        for (;;) {
            sockaddr_in cli{};
            int len = sizeof(cli);
            SOCKET cs = accept(m_listenSock, reinterpret_cast<sockaddr*>(&cli), &len);
            if (cs == INVALID_SOCKET) break;
            u_long nb = 1;
            ioctlsocket(cs, FIONBIO, &nb);
            int nodelay = 1;
            setsockopt(cs, IPPROTO_TCP, TCP_NODELAY, reinterpret_cast<const char*>(&nodelay), sizeof(nodelay));

            const uint32_t pid = m_nextPeerId++;
            HostPeer hp;
            hp.id = pid;
            hp.sock = cs;
            hp.style.name = "Player" + std::to_string(pid);
            m_peers[pid] = std::move(hp);
        }

        // 2. Service existing peers
        std::vector<uint32_t> dead;
        for (auto& kv : m_peers) {
            HostPeer& hp = kv.second;
            if (!pumpRecv(hp.sock, hp.recvBuf)) {
                dead.push_back(kv.first);
                continue;
            }
            // Parse complete framed packets
            while (hp.recvBuf.size() >= 4) {
                size_t off = 0;
                uint32_t pktLen = 0;
                detail::readU32(hp.recvBuf.data(), hp.recvBuf.size(), off, pktLen);
                if (pktLen == 0 || pktLen > 32u * 1024u * 1024u) { dead.push_back(kv.first); break; }
                if (hp.recvBuf.size() < 4 + pktLen) break;
                const uint8_t type = hp.recvBuf[4];
                const uint8_t* pl = hp.recvBuf.data() + 5;
                const size_t plLen = pktLen - 1;
                handleHostPacket(hp, type, pl, plLen);
                hp.recvBuf.erase(hp.recvBuf.begin(), hp.recvBuf.begin() + 4 + pktLen);
            }
            flushSend(hp.sock, hp.sendBuf);
        }

        // 3. Remove disconnected peers
        for (uint32_t pid : dead) {
            auto it = m_peers.find(pid);
            if (it == m_peers.end()) continue;
            const std::string name = it->second.style.name;
            closesocket(it->second.sock);
            m_peers.erase(it);

            auto pit = players.find(pid);
            if (pit != players.end()) {
                if (pit->second.entityId != engine::kNoEntity)
                    m_pendingDestroyEntities.push_back(pit->second.entityId);
                players.erase(pit);
            }
            std::vector<uint8_t> pl;
            detail::appendU32(pl, pid);
            broadcastHost(detail::framePacket(detail::kMsgPeerLeave, pl), 0);
            pushSystemMsg(name + " left the game.");
            std::vector<uint8_t> cpl;
            detail::appendStr(cpl, "System");
            detail::appendStr(cpl, name + " left the game.");
            broadcastHost(detail::framePacket(detail::kMsgChat, cpl), 0);
        }
    }

    void handleHostPacket(HostPeer& hp, uint8_t type, const uint8_t* pl, size_t len) {
        size_t off = 0;
        if (type == detail::kMsgHello) {
            AvatarStyle st;
            if (!detail::readAvatar(pl, len, off, st)) return;
            if (st.name.empty()) st.name = "Player" + std::to_string(hp.id);
            hp.style = st;
            hp.welcomed = true;

            // Send WELCOME with assigned ID + full scene JSON
            {
                std::vector<uint8_t> wpl;
                detail::appendU32(wpl, hp.id);
                detail::appendStr(wpl, sceneJson);
                queueSend(hp.sendBuf, detail::framePacket(detail::kMsgWelcome, wpl));
            }
            // Send host avatar to new peer
            {
                std::vector<uint8_t> jpl;
                detail::appendU32(jpl, m_localId);
                detail::appendAvatar(jpl, m_localStyle);
                queueSend(hp.sendBuf, detail::framePacket(detail::kMsgPeerJoin, jpl));
            }
            // Send existing peers to new peer
            for (const auto& kv : m_peers) {
                if (kv.first == hp.id || !kv.second.welcomed) continue;
                std::vector<uint8_t> jpl;
                detail::appendU32(jpl, kv.first);
                detail::appendAvatar(jpl, kv.second.style);
                queueSend(hp.sendBuf, detail::framePacket(detail::kMsgPeerJoin, jpl));
            }
            // Register locally on host
            RemotePlayer& rp = players[hp.id];
            rp.id = hp.id; rp.name = hp.style.name; rp.avatar = hp.style; rp.style = hp.style;

            // Notify everyone else of the new peer
            {
                std::vector<uint8_t> jpl;
                detail::appendU32(jpl, hp.id);
                detail::appendAvatar(jpl, hp.style);
                broadcastHost(detail::framePacket(detail::kMsgPeerJoin, jpl), hp.id);
            }
            const std::string msg = hp.style.name + " joined the game!";
            pushSystemMsg(msg);
            std::vector<uint8_t> cpl;
            detail::appendStr(cpl, "System");
            detail::appendStr(cpl, msg);
            broadcastHost(detail::framePacket(detail::kMsgChat, cpl), 0);
        } else if (type == detail::kMsgState) {
            uint32_t pid = 0; float x = 0, y = 0, z = 0, yaw = 0, spd = 0; uint8_t iw = 0;
            if (!detail::readU32(pl, len, off, pid) ||
                !detail::readF32(pl, len, off, x) || !detail::readF32(pl, len, off, y) || !detail::readF32(pl, len, off, z) ||
                !detail::readF32(pl, len, off, yaw) || !detail::readF32(pl, len, off, spd) ||
                !detail::readU8(pl, len, off, iw)) return;
            pid = hp.id; // authoritative sender ID
            auto& rp = players[pid];
            rp.id = pid; rp.name = hp.style.name; rp.avatar = hp.style; rp.style = hp.style;
            rp.tx = x; rp.ty = y; rp.tz = z; rp.tyaw = yaw; rp.speed = spd; rp.inWater = (iw != 0);
            if (!rp.hasState) { rp.x = x; rp.y = y; rp.z = z; rp.yaw = yaw; rp.hasState = true; }

            std::vector<uint8_t> rpl;
            detail::appendU32(rpl, pid);
            detail::appendF32(rpl, x); detail::appendF32(rpl, y); detail::appendF32(rpl, z);
            detail::appendF32(rpl, yaw); detail::appendF32(rpl, spd); detail::appendU8(rpl, iw);
            broadcastHost(detail::framePacket(detail::kMsgState, rpl), hp.id);
        } else if (type == detail::kMsgChat) {
            std::string sender, text;
            if (!detail::readStr(pl, len, off, sender) || !detail::readStr(pl, len, off, text)) return;
            sender = hp.style.name;
            pushChat(sender, sender + ": " + text);
            std::vector<uint8_t> cpl;
            detail::appendStr(cpl, sender);
            detail::appendStr(cpl, text);
            broadcastHost(detail::framePacket(detail::kMsgChat, cpl), 0);
        } else if (type == detail::kMsgWaterImpulse) {
            uint32_t n = 0;
            if (!detail::readU32(pl, len, off, n) || n > 16) return;
            std::vector<uint8_t> rpl;
            detail::appendU32(rpl, n);
            for (uint32_t i = 0; i < n; ++i) {
                engine::WaterImpulse imp{};
                if (!detail::readF32(pl, len, off, imp.x) || !detail::readF32(pl, len, off, imp.z) ||
                    !detail::readF32(pl, len, off, imp.radius) || !detail::readF32(pl, len, off, imp.strength)) return;
                if (m_remoteImpulses.size() < 24) m_remoteImpulses.push_back(imp);
                detail::appendF32(rpl, imp.x); detail::appendF32(rpl, imp.z);
                detail::appendF32(rpl, imp.radius); detail::appendF32(rpl, imp.strength);
            }
            broadcastHost(detail::framePacket(detail::kMsgWaterImpulse, rpl), hp.id);
        }
    }

    void pollClient() {
        if (m_clientSock == INVALID_SOCKET) return;
        if (m_clientConnecting) {
            fd_set wfds, efds;
            FD_ZERO(&wfds); FD_ZERO(&efds);
            FD_SET(m_clientSock, &wfds);
            FD_SET(m_clientSock, &efds);
            timeval tv{0, 0};
            int sel = select(0, nullptr, &wfds, &efds, &tv);
            if (sel <= 0) return;
            if (FD_ISSET(m_clientSock, &efds)) {
                status = "Connection refused";
                disconnect();
                status = "Connection refused";
                return;
            }
            if (FD_ISSET(m_clientSock, &wfds)) {
                int soErr = 0; int slen = sizeof(soErr);
                getsockopt(m_clientSock, SOL_SOCKET, SO_ERROR, reinterpret_cast<char*>(&soErr), &slen);
                if (soErr != 0) {
                    disconnect();
                    status = "Connection failed";
                    return;
                }
                m_clientConnecting = false;
                progress = 0.25f;
                status = "Connected, downloading world...";
                std::vector<uint8_t> hpl;
                detail::appendAvatar(hpl, m_localStyle);
                queueSend(m_clientSend, detail::framePacket(detail::kMsgHello, hpl));
            }
        }

        flushSend(m_clientSock, m_clientSend);
        if (!pumpRecv(m_clientSock, m_clientRecv)) {
            disconnect();
            status = "Disconnected from host";
            return;
        }

        // Update download progress while receiving WELCOME scene packet
        if (downloadingScene && m_clientRecv.size() >= 4) {
            size_t off = 0; uint32_t need = 0;
            detail::readU32(m_clientRecv.data(), m_clientRecv.size(), off, need);
            if (need > 0)
                progress = std::clamp((float)m_clientRecv.size() / (float)(need + 4), 0.1f, 0.99f);
        }

        while (m_clientRecv.size() >= 4) {
            size_t off = 0;
            uint32_t pktLen = 0;
            detail::readU32(m_clientRecv.data(), m_clientRecv.size(), off, pktLen);
            if (pktLen == 0 || pktLen > 32u * 1024u * 1024u) { disconnect(); status = "Protocol error"; return; }
            if (m_clientRecv.size() < 4 + pktLen) break;
            const uint8_t type = m_clientRecv[4];
            const uint8_t* pl = m_clientRecv.data() + 5;
            const size_t plLen = pktLen - 1;
            handleClientPacket(type, pl, plLen);
            m_clientRecv.erase(m_clientRecv.begin(), m_clientRecv.begin() + 4 + pktLen);
        }
    }

    void handleClientPacket(uint8_t type, const uint8_t* pl, size_t len) {
        size_t off = 0;
        if (type == detail::kMsgWelcome) {
            uint32_t myId = 0;
            std::string world;
            if (!detail::readU32(pl, len, off, myId) || !detail::readStr(pl, len, off, world)) return;
            m_localId = myId;
            sceneJson = std::move(world);
            downloadingScene = false;
            connected = true;
            progress = 1.0f;
            status = "Connected (port " + std::to_string(m_port) + ")";
            pushSystemMsg("Joined multiplayer server!");
        } else if (type == detail::kMsgPeerJoin) {
            uint32_t pid = 0; AvatarStyle st;
            if (!detail::readU32(pl, len, off, pid) || !detail::readAvatar(pl, len, off, st)) return;
            if (pid == m_localId) return;
            auto& rp = players[pid];
            rp.id = pid; rp.name = st.name; rp.avatar = st; rp.style = st;
        } else if (type == detail::kMsgPeerLeave) {
            uint32_t pid = 0;
            if (!detail::readU32(pl, len, off, pid)) return;
            auto it = players.find(pid);
            if (it != players.end()) {
                if (it->second.entityId != engine::kNoEntity)
                    m_pendingDestroyEntities.push_back(it->second.entityId);
                players.erase(it);
            }
        } else if (type == detail::kMsgState) {
            uint32_t pid = 0; float x = 0, y = 0, z = 0, yaw = 0, spd = 0; uint8_t iw = 0;
            if (!detail::readU32(pl, len, off, pid) ||
                !detail::readF32(pl, len, off, x) || !detail::readF32(pl, len, off, y) || !detail::readF32(pl, len, off, z) ||
                !detail::readF32(pl, len, off, yaw) || !detail::readF32(pl, len, off, spd) ||
                !detail::readU8(pl, len, off, iw)) return;
            if (pid == m_localId) return;
            auto& rp = players[pid];
            rp.id = pid;
            rp.tx = x; rp.ty = y; rp.tz = z; rp.tyaw = yaw; rp.speed = spd; rp.inWater = (iw != 0);
            if (!rp.hasState) { rp.x = x; rp.y = y; rp.z = z; rp.yaw = yaw; rp.hasState = true; }
        } else if (type == detail::kMsgChat) {
            std::string sender, text;
            if (!detail::readStr(pl, len, off, sender) || !detail::readStr(pl, len, off, text)) return;
            if (sender == "System") pushSystemMsg(text);
            else pushChat(sender, sender + ": " + text);
        } else if (type == detail::kMsgWaterImpulse) {
            uint32_t n = 0;
            if (!detail::readU32(pl, len, off, n) || n > 16) return;
            for (uint32_t i = 0; i < n; ++i) {
                engine::WaterImpulse imp{};
                if (!detail::readF32(pl, len, off, imp.x) || !detail::readF32(pl, len, off, imp.z) ||
                    !detail::readF32(pl, len, off, imp.radius) || !detail::readF32(pl, len, off, imp.strength)) break;
                if (m_remoteImpulses.size() < 24) m_remoteImpulses.push_back(imp);
            }
        } else if (type == detail::kMsgWorldState) {
            float wt = 0.f;
            if (!detail::readF32(pl, len, off, wt)) return;
            m_hostWaterTime = wt;
            m_hasHostWaterTime = true;
            uint32_t count = 0;
            if (!detail::readU32(pl, len, off, count)) return;
            if (count > 4096) return;
            for (uint32_t i = 0; i < count; ++i) {
                uint32_t eid = 0;
                WorldObjState ws;
                if (!detail::readU32(pl, len, off, eid) ||
                    !detail::readF32(pl, len, off, ws.pos.x) || !detail::readF32(pl, len, off, ws.pos.y) || !detail::readF32(pl, len, off, ws.pos.z) ||
                    !detail::readF32(pl, len, off, ws.rot.x) || !detail::readF32(pl, len, off, ws.rot.y) || !detail::readF32(pl, len, off, ws.rot.z) ||
                    !detail::readF32(pl, len, off, ws.scale.x) || !detail::readF32(pl, len, off, ws.scale.y) || !detail::readF32(pl, len, off, ws.scale.z) ||
                    !detail::readF32(pl, len, off, ws.vel.x) || !detail::readF32(pl, len, off, ws.vel.y) || !detail::readF32(pl, len, off, ws.vel.z))
                    break;
                m_worldTargets[eid] = ws;
            }
        }
    }
#endif

    void broadcastWorldState(const engine::Scene& scene) {
#ifdef _WIN32
        if (m_peers.empty()) return;
        std::vector<uint8_t> pl;
        detail::appendF32(pl, m_hostWaterTime);
        uint32_t count = 0;
        // Reserve header space for count at bytes 4..7
        detail::appendU32(pl, 0);
        const engine::EntityId rootId = scene.root();
        scene.forEach([&](const engine::Entity& e) {
            if (e.id == rootId || e.player || e.remotePlayer || e.anchored) return;
            if (e.shape == engine::Shape::None || e.shape == engine::Shape::Water) return;
            if (count >= 4096) return;
            const glm::vec3 vel = m_physics ? m_physics->velocity(e.id) : glm::vec3(0.f);
            detail::appendU32(pl, (uint32_t)e.id);
            detail::appendF32(pl, e.position.x); detail::appendF32(pl, e.position.y); detail::appendF32(pl, e.position.z);
            detail::appendF32(pl, e.rotation.x); detail::appendF32(pl, e.rotation.y); detail::appendF32(pl, e.rotation.z);
            detail::appendF32(pl, e.scale.x);    detail::appendF32(pl, e.scale.y);    detail::appendF32(pl, e.scale.z);
            detail::appendF32(pl, vel.x);        detail::appendF32(pl, vel.y);        detail::appendF32(pl, vel.z);
            ++count;
        });
        // Patch count in little-endian at bytes 4..7
        pl[4] = (uint8_t)(count & 0xFF);
        pl[5] = (uint8_t)((count >> 8) & 0xFF);
        pl[6] = (uint8_t)((count >> 16) & 0xFF);
        pl[7] = (uint8_t)((count >> 24) & 0xFF);
        broadcastHost(detail::framePacket(detail::kMsgWorldState, pl), 0);
#else
        (void)scene;
#endif
    }

    void syncWorldObjects(engine::Scene& scene, float dt) {
        // Smart server reconciliation with velocity sync so balls/crates stay responsive AND identical.
        const float blend = 1.0f - std::exp(-12.0f * std::max(dt, 0.001f));
        for (const auto& kv : m_worldTargets) {
            engine::Entity* e = scene.get((engine::EntityId)kv.first);
            if (!e || e->player || e->remotePlayer || e->id == scene.root()) continue;
            const WorldObjState& ws = kv.second;
            const float err = glm::length(ws.pos - e->position);
            if (err > 2.0f) {
                e->position = ws.pos;
                e->rotation = ws.rot;
                e->scale = ws.scale;
                if (m_physics) m_physics->setVelocity(e->id, ws.vel);
            } else if (err > 0.05f) {
                e->position += (ws.pos - e->position) * blend;
                e->scale += (ws.scale - e->scale) * blend;
                for (int i = 0; i < 3; ++i) {
                    float d = std::fmod(ws.rot[i] - e->rotation[i] + 540.f, 360.f) - 180.f;
                    e->rotation[i] += d * blend;
                }
                if (m_physics) {
                    const glm::vec3 curV = m_physics->velocity(e->id);
                    m_physics->setVelocity(e->id, curV + (ws.vel - curV) * blend);
                }
            }
        }
    }

    void flushDestroyedEntities(engine::Scene& scene) {
        for (engine::EntityId eid : m_pendingDestroyEntities) {
            if (scene.get(eid)) scene.destroy(eid);
        }
        m_pendingDestroyEntities.clear();
    }

    void syncRemoteAvatars(engine::Scene& scene, float dt) {
        const float blend = 1.0f - std::exp(-16.0f * std::max(dt, 0.001f));
        for (auto& kv : players) {
            RemotePlayer& rp = kv.second;
            if (!rp.hasState) continue;
            rp.x += (rp.tx - rp.x) * blend;
            rp.y += (rp.ty - rp.y) * blend;
            rp.z += (rp.tz - rp.z) * blend;
            float dy = rp.tyaw - rp.yaw;
            while (dy > 3.14159265f) dy -= 6.2831853f;
            while (dy < -3.14159265f) dy += 6.2831853f;
            rp.yaw += dy * blend;

            engine::Entity* e = (rp.entityId != engine::kNoEntity) ? scene.get(rp.entityId) : nullptr;
            if (!e) {
                rp.entityId = engine::createPlayer(scene, {rp.x, rp.y, rp.z}, scene.root());
                e = scene.get(rp.entityId);
                if (!e) continue;
                e->player = false; // never hijacked as local camera player!
                e->remotePlayer = true; // still collides with & pushes physics props on host!
                e->name = rp.style.name.empty() ? ("Peer_" + std::to_string(rp.id)) : rp.style.name;
                e->skinColor = rp.style.skin;
                e->shirtColor = rp.style.shirt;
                e->pantsColor = rp.style.pants;
                engine::applyPlayerColors(scene, rp.entityId);
            }
            e->position = {rp.x, rp.y, rp.z};
            e->rotation.y = glm::degrees(rp.yaw);
            rp.animTime += dt * (rp.speed > 1.0f ? 1.15f : 0.7f);
            const char* clipName = rp.inWater ? "Swim" : (rp.speed > 1.0f ? "Walk" : "Idle");
            if (const engine::AnimationClip* c = scene.findClip(clipName)) {
                engine::applyClip(scene, rp.entityId, *c, rp.animTime);
            }
        }
    }
};

using Client = MultiplayerSession;

} // namespace player_net
