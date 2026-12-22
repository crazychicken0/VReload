#pragma once

#include "AmmoProbe.h"
#include "ReloadRecorder.h"

#include <future>

namespace vreload
{
    /**
     * bLearnReloads: a mod's gun with no reload script gets one the first time it's reloaded. The magazine release then
     * plays the game's own reload once, with the manual reload stepped aside; it is recorded (ReloadRecorder), made into
     * a script (ReloadBuilder, on a thread of its own) and saved in ReloadScripts::learnedFolder(). Every reload after it
     * is by hand, in later sessions too.
     *
     * A gun whose reload can't be made into a script is remembered as such, and keeps the reload it had.
     * Game thread only.
     */
    class ReloadLearner
    {
    public:
        struct Status
        {
            std::string step = "idle";
            std::string gun;
            std::string result; // how the last one ended
        };

        // whether the magazine release on this gun should teach its reload, instead of taking its magazine out
        [[nodiscard]] static bool canLearn(const AmmoSnapshot& snap);

        void start(const AmmoSnapshot& snap, const std::string& gunMagazineKey);
        void onFrameUpdate(const AmmoSnapshot& snap);

        // the game's reload is playing: the manual reload stays out of its way
        [[nodiscard]] bool isRunning() const
        {
            return _step == Step::Empty || _step == Step::Reload;
        }

        // true once, when the gun is the manual reload's again
        [[nodiscard]] bool takeDone()
        {
            return std::exchange(_done, false);
        }

        // whether a mod that is on adds a gun with a reload to learn
        [[nodiscard]] static bool hasModdedGuns();

        // the README beside the guns' folders, written when it is missing or another version's
        static void writeReadme();

        // another version's script made anew from the recording kept beside it, the gun's reload not played again; false
        // when that isn't there
        static bool rebuild(const std::filesystem::path& script);

        // a save loads: what's playing is given up
        void reset();

        [[nodiscard]] Status status() const;

    private:
        enum class Step : std::uint8_t
        {
            Idle,
            Empty, // the gun emptied, about to reload
            Reload, // the game's reload plays
            Build, // the script is made of it
        };

        struct Built
        {
            std::filesystem::path path;
            std::string problem;
        };

        [[nodiscard]] float secondsInStep() const;
        void go(Step step);
        void giveUp(const AmmoSnapshot& snap, std::string_view why, bool counts);
        void finishBuild();

        // the recording made into a script file, or into one that says why there is none
        [[nodiscard]] static Built build(const std::filesystem::path& recording, const std::filesystem::path& script);

        Step _step = Step::Idle;
        std::chrono::steady_clock::time_point _stepStart;
        std::chrono::steady_clock::time_point _countChangedAt;
        std::uint32_t _lastCount = 0;
        std::uint32_t _formId = 0;
        std::string _gun;
        std::string _result;
        std::filesystem::path _recording;
        std::filesystem::path _script;
        ReloadRecorder _recorder;
        std::future<Built> _building;
        bool _done = false;

        // the times each gun's reload was played and not learned, this run of the game
        inline static std::map<std::uint32_t, int> _failures;
    };
}
