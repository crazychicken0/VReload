#pragma once

namespace vreload
{
    /**
     * Keeps the game's reload animation from playing while the manual reload runs the gun.
     *
     * The game's auto-reload starts on the shot that empties the gun, before VReload can take the trigger, so its
     * animation plays (its refill is vetoed). The player's animation graph events go through the player's
     * IAnimationGraphManagerHolder::NotifyAnimationGraphImpl, whose vtable slot this patches: an event whose name starts
     * with "reload" is dropped while blocking is on. Every distinct event name is logged once, to find the right ones.
     *
     * install() on the game thread with the player loaded; setBlocking() each frame. The hook runs on whatever thread
     * notifies the graph, so it reads only an atomic and the name set under its mutex.
     */
    class ReloadAnimBlock
    {
    public:
        static void install();
        static void setBlocking(bool blocking);

        // drops 'boltChargeStart' as well: the game's bolt animation after a shot, on a gun whose bolt the hand works
        static void setBlockingBoltCharge(bool blocking);

        // whether the game sent the player's graph 'boltChargeStart' (a bolt action's shot: the bolt is to be worked)
        // since the last call
        static bool takeBoltCharge();

        // whether the game asked for its reload (the dropped event) since the last call
        static bool takeReloadRequest();

    private:
        static bool hookNotify(RE::IAnimationGraphManagerHolder* holder, const RE::BSFixedString& eventName);

        inline static std::uintptr_t _original = 0;
        inline static std::atomic<bool> _blocking = false;
        inline static std::atomic<bool> _blockingBoltCharge = false;
        inline static std::atomic<bool> _boltCharged = false;
        inline static std::atomic<bool> _reloadRequested = false;
        inline static std::mutex _seenMutex;
        inline static std::set<std::string> _seen;
    };
}
