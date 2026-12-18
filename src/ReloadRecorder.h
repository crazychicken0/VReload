#pragma once

namespace vreload
{
    /**
     * Records the game's own reload animation of the drawn gun, frame by frame, to a file: the reference for every step
     * of a manual reload (what moves, where to, in what order, and where the hands are meanwhile).
     *
     * Each frame from begin() to end(): every node under the first-person "Weapon" node, as a transform in the weapon's
     * space and its hidden bit, written only when it changed; both hands (and the offhand's fingertips) in the weapon's
     * space; the loaded ammo; and the player's animation graph events of that frame (the clips' annotations, such as
     * "reloadComplete"), caught by hooking the player's BSTEventSink<BSAnimationGraphEvent> vtable slot.
     *
     * The file, NDJSON, is <My Games>\Fallout4VR\F4SE\VReload\ReloadAnims\<form id>_<name>.ndjson: a header line with the
     * gun and its node tree (name, parent), then one line per frame. tools\reload-anims reads them.
     *
     * Game thread only, but the event hook, which runs on whatever thread sends the event, only appends under a mutex.
     */
    class ReloadRecorder
    {
    public:
        static void installEventHook();

        void begin(const RE::TESObjectWEAP* gun, std::string_view magazineKey);
        void frame(int ammoCount);
        void end(std::string_view outcome);

        [[nodiscard]] bool isRecording() const
        {
            return _file.is_open();
        }

        [[nodiscard]] static std::filesystem::path pathFor(const RE::TESObjectWEAP* gun);

        // the file name of the plugin the gun is from, by the load order place in its form ID
        [[nodiscard]] static std::string pluginOf(const RE::TESObjectWEAP* gun);

    private:
        using SinkProcess = RE::BSEventNotifyControl (*)(RE::BSTEventSink<RE::BSAnimationGraphEvent>*, const RE::BSAnimationGraphEvent&,
            RE::BSTEventSource<RE::BSAnimationGraphEvent>*);
        static RE::BSEventNotifyControl hookProcessEvent(RE::BSTEventSink<RE::BSAnimationGraphEvent>* sink, const RE::BSAnimationGraphEvent& event,
            RE::BSTEventSource<RE::BSAnimationGraphEvent>* source);

        struct Written
        {
            std::array<float, 12> transform{};
            bool hidden = false;
        };

        std::ofstream _file;
        std::filesystem::path _path;
        std::chrono::steady_clock::time_point _start;
        int _frame = 0;
        std::map<std::string, Written> _last;

        inline static std::uintptr_t _original = 0;
        inline static std::mutex _eventsMutex;
        inline static std::vector<std::string> _events;
        inline static std::atomic<bool> _collecting = false;
    };
}
