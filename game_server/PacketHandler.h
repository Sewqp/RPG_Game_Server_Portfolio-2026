#pragma once
#include <memory>
#include <cstddef>
#include "Session.h"
#include "Packet.h"

class PacketHandler {
public:
    static PacketHandler& GetInstance();
    void Handle(std::shared_ptr<Session> session, char* data, size_t size);
private:
    PacketHandler() = default;
    ~PacketHandler() = default;
    PacketHandler(const PacketHandler&) = delete;
    PacketHandler& operator=(const PacketHandler&) = delete;

    void OnAdventureInfo(std::shared_ptr<Session>, PKT_Adventure*);
    void OnGuildInfo(std::shared_ptr<Session>, PKT_Guild*);
    void OnCharacterInfo(std::shared_ptr<Session>, PKT_Character*);
    void OnStatQuery(std::shared_ptr<Session>, const PKT_StatQuery&);
    void OnItemDictionary(std::shared_ptr<Session>, PKT_ItemDictionary*);
    void OnItemInstance(std::shared_ptr<Session>, PKT_ItemInstance*);
    void OnInventory(std::shared_ptr<Session>, PKT_Inventory*);
    void OnAuction(std::shared_ptr<Session>, PKT_Auction*);
    bool CanPlay(const Session&, uint64_t character);
    void OnDungeon(std::shared_ptr<Session>, PacketID, const char*, size_t);
};
