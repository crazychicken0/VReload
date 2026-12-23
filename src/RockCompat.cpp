#include "RockCompat.h"

#include <Windows.h>

#include "Config.h"

/**
 * The parts of ROCK's provider API VReload calls, from its public headers (include/ROCK/, GPL-3.0): major 1 as ROCK 0.9x
 * has it, major 2 as ROCK 1.0.0 to 1.0.4. A table is an array of functions; the slots used are the same in every minor of
 * a major, which only adds at the end. Each record starts with its size, which ROCK checks.
 */
namespace
{
    // ROCK's Status: Ok is 0
    constexpr std::uint32_t STATUS_OK = 0;
    constexpr std::uint32_t STATUS_NOT_CONNECTED = ~0u;

    constexpr std::uint32_t INTERFACE_CORE = 1;
    constexpr std::uint32_t INTERFACE_GRAB = 4;
    constexpr std::uint32_t PERMISSION_WRITE = 2;
    constexpr std::uint32_t RELOAD_RESERVED = 1;
    constexpr std::uint32_t HAND_RIGHT = 1;
    constexpr std::uint32_t HAND_LEFT = 2;

    // renewed every frame, so it outlives a late frame and ends by itself soon after the last one
    constexpr std::uint32_t LEASE_FRAMES = 10;

    struct Descriptor
    {
        std::uint32_t size;
        std::uint32_t interfaceId;
        std::uint32_t major;
        std::uint32_t minor;
        std::uint32_t tableByteSize;
        std::uint32_t requiredCoreMajor;
        std::uint32_t requiredCoreMinor;
        std::uint32_t reserved;
        void* const* table;
    };

    static_assert(sizeof(Descriptor) == 40);

    using QueryInterface = std::uint32_t(__cdecl*)(std::uint32_t id, std::uint32_t major, std::uint32_t minimumMinor, std::uint32_t minimumBytes, const Descriptor** out) noexcept;
    using RegisterConsumer = std::uint32_t(__cdecl*)(const void* registration, void* owner) noexcept;
    using BindInterface = std::uint32_t(__cdecl*)(std::uint64_t owner, std::uint32_t id, std::uint32_t major, std::uint32_t permissions) noexcept;
    using Reserve = std::uint32_t(__cdecl*)(std::uint64_t owner, const void* request) noexcept;
    using ReleaseReservation = std::uint32_t(__cdecl*)(std::uint64_t owner) noexcept;

    struct Registration2
    {
        std::uint32_t size = sizeof(Registration2);
        std::uint32_t version = 1;
        char modName[64]{ "VReload" };
    };

    struct Registration1
    {
        std::uint32_t size = sizeof(Registration1);
        std::uint32_t version = 1;
        char modName[64]{ "VReload" };
        std::uint32_t reserved[7]{};
    };

    struct Owner2
    {
        std::uint32_t size = sizeof(Owner2);
        std::uint32_t version = 1;
        std::uint64_t ownerToken = 0;
        std::uint32_t providerGeneration = 0;
    };

    struct Owner1
    {
        std::uint32_t size = sizeof(Owner1);
        std::uint32_t version = 1;
        std::uint64_t ownerToken = 0;
        std::uint32_t providerGeneration = 0;
        std::uint32_t reserved[6]{};
    };

    // a generation of 0 isn't checked
    struct Request2
    {
        std::uint32_t size = sizeof(Request2);
        std::uint32_t version = 1;
        std::uint32_t weaponSlot = 0;
        std::uint32_t hand = 0;
        std::uint32_t reservation = RELOAD_RESERVED;
        std::uint32_t leaseFrames = LEASE_FRAMES;
        std::uint32_t generations[3]{};
    };

    struct Request1
    {
        std::uint32_t size = sizeof(Request1);
        std::uint32_t version = 1;
        std::uint32_t reservation = RELOAD_RESERVED;
        std::uint32_t leaseFrames = LEASE_FRAMES;
        std::uint32_t generations[3]{};
        std::uint32_t reserved[7]{};
    };

    static_assert(sizeof(Registration1) == 100 && sizeof(Registration2) == 72);
    static_assert(sizeof(Owner1) == 48 && sizeof(Owner2) == 24);
    static_assert(sizeof(Request1) == 56 && sizeof(Request2) == 36);

    // where each function is in its table, and how many functions the table has at least
    struct Slots
    {
        std::size_t registerConsumer;
        std::size_t bindInterface;
        std::uint32_t coreCount;
        std::size_t acquire;
        std::size_t renew;
        std::size_t release;
        std::uint32_t grabCount;
    };

    constexpr Slots slotsOf(const std::uint32_t major)
    {
        return major == 1 ? Slots{ 3, 10, 12, 6, 7, 8, 17 } : Slots{ 3, 7, 9, 9, 10, 11, 27 };
    }

    /**
     * The start of Heisenberg's public interface, revision 1 (GetHeisenbergAPI(1)): the order of its functions is its
     * contract. Only the ones VReload calls have their types.
     */
    struct HeisenbergApi
    {
        virtual unsigned int getBuildNumber() = 0;
        virtual bool isHoldingObject(bool isLeft) = 0;
        virtual bool isPulling(bool isLeft) = 0;
        virtual bool canGrabObject(bool isLeft) = 0;
        virtual void unused4() = 0; // GetGrabbedObject
        virtual void unused5() = 0; // GetGrabbedNodeName
        virtual void unused6() = 0; // GetViewCasterTarget
        virtual void unused7() = 0; // GetPrimaryWandTarget
        virtual void unused8() = 0; // GetSecondaryWandTarget
        virtual void unused9() = 0; // GetSelectedObject
        virtual void unused10() = 0; // GrabObject
        virtual void unused11() = 0; // DropObject
        virtual void unused12() = 0; // ForceEndGrab
        virtual void disableHand(bool isLeft) = 0;
        virtual void enableHand(bool isLeft) = 0;
        virtual bool isHandDisabled(bool isLeft) = 0;

    protected:
        ~HeisenbergApi() = default;
    };

    using GetHeisenbergApi = void* (*)(unsigned int);

    QueryInterface queryInterface()
    {
        const auto* rock = GetModuleHandleW(L"ROCK.dll");
        return rock ? reinterpret_cast<QueryInterface>(GetProcAddress(const_cast<HMODULE>(rock), "ROCKAPI_QueryInterfaceV1")) : nullptr;
    }

    void* const* findTable(const QueryInterface query, const std::uint32_t id, const std::uint32_t major, const std::uint32_t functions)
    {
        const Descriptor* descriptor = nullptr;
        const auto bytes = functions * static_cast<std::uint32_t>(sizeof(void*));
        if (query(id, major, 0, bytes, &descriptor) != STATUS_OK || !descriptor || descriptor->size != sizeof(Descriptor) || descriptor->tableByteSize < bytes) {
            return nullptr;
        }
        return descriptor->table;
    }
}

namespace vreload
{
    void RockCompat::initialize()
    {
        _rock = GetModuleHandleW(L"ROCK.dll") != nullptr;
        _heisenberg = GetModuleHandleW(L"Heisenberg_F4VR.dll") != nullptr;
        if (_heisenberg) {
            const auto getApi = reinterpret_cast<GetHeisenbergApi>(GetProcAddress(GetModuleHandleW(L"Heisenberg_F4VR.dll"), "GetHeisenbergAPI"));
            _heisenbergApi = getApi ? getApi(1) : nullptr;
            if (_heisenbergApi) {
                logger::info("ROCK: Heisenberg runs (build {}), with its own copy of ROCK; the offhand takes no objects while a reload has it",
                    static_cast<HeisenbergApi*>(_heisenbergApi)->getBuildNumber());
            } else {
                logger::info("ROCK: Heisenberg runs, with its own copy of ROCK and no interface for other mods");
            }
        }
        if (!_rock) {
            return;
        }
        if (connect(2) || connect(1)) {
            logger::info("ROCK: connected to its provider API {}; the offhand is reserved while a reload works it", _major);
        } else {
            logger::warn("ROCK: no provider API VReload knows; it may take the gun with the hand that reloads");
        }
    }

    bool RockCompat::connect(const std::uint32_t major)
    {
        const auto query = queryInterface();
        if (!query) {
            return false;
        }
        const auto slots = slotsOf(major);
        auto* const* core = findTable(query, INTERFACE_CORE, major, slots.coreCount);
        auto* const* grab = findTable(query, INTERFACE_GRAB, major, slots.grabCount);
        if (!core || !grab) {
            return false;
        }
        const auto registerConsumer = reinterpret_cast<RegisterConsumer>(core[slots.registerConsumer]);
        std::uint64_t token = 0;
        std::uint32_t status = STATUS_OK;
        if (major == 1) {
            const Registration1 registration;
            Owner1 owner;
            status = registerConsumer(&registration, &owner);
            token = owner.ownerToken;
        } else {
            const Registration2 registration;
            Owner2 owner;
            status = registerConsumer(&registration, &owner);
            token = owner.ownerToken;
        }
        if (status == STATUS_OK) {
            status = reinterpret_cast<BindInterface>(core[slots.bindInterface])(token, INTERFACE_GRAB, major, PERMISSION_WRITE);
        }
        if (status != STATUS_OK) {
            logger::warn("ROCK: its provider API {} refused VReload (status {})", major, status);
            return false;
        }
        _major = major;
        _grab = grab;
        _owner = token;
        return true;
    }

    bool RockCompat::usesRockReload()
    {
        // a release the player put on another button is kept; one put on A is ROCK's too, or every A would release the
        // magazine, also the one that takes something from a container
        const auto& release = g_config.magReleaseBinding;
        const bool onA = release.button == vr::k_EButton_A && release.type == input::ActivationType::Press;
        const bool onGrip = release.button == vr::k_EButton_Grip && g_config.rockReloadButton;
        // beside Heisenberg the two copies of ROCK patch the same code, and A reaches no reload: the grip stays the release
        return _rock && !_heisenberg && (onA || onGrip) && release.hand == input::Hand::Primary;
    }

    std::uint32_t RockCompat::request(const std::size_t slot)
    {
        const auto reserve = reinterpret_cast<Reserve>(_grab[slot]);
        if (_major == 1) {
            const Request1 request;
            return reserve(_owner, &request);
        }
        Request2 request;
        request.hand = RE::VRSettings::IsLeftHandedMode() ? HAND_RIGHT : HAND_LEFT;
        return reserve(_owner, &request);
    }

    bool RockCompat::isOffhandHolding()
    {
        auto* api = static_cast<HeisenbergApi*>(_heisenbergApi);
        const bool isLeft = !RE::VRSettings::IsLeftHandedMode();
        return api && (api->isHoldingObject(isLeft) || api->isPulling(isLeft));
    }

    void RockCompat::setHeisenbergGrabbing(const bool on)
    {
        auto* api = static_cast<HeisenbergApi*>(_heisenbergApi);
        if (!api || on != _grabbingOff) {
            return;
        }
        if (on) {
            api->enableHand(_offIsLeft);
            _grabbingOff = false;
            return;
        }
        const bool isLeft = !RE::VRSettings::IsLeftHandedMode();
        // a hand that holds something keeps it, and one another mod turned off is that mod's to turn on
        if (isOffhandHolding() || api->isHandDisabled(isLeft)) {
            return;
        }
        api->disableHand(isLeft);
        if (!api->isHandDisabled(isLeft)) {
            logger::warn("ROCK: Heisenberg doesn't turn the offhand's grabbing off; left alone from here on");
            _heisenbergApi = nullptr;
            return;
        }
        _grabbingOff = true;
        _offIsLeft = isLeft;
    }

    void RockCompat::reserveOffhand(const bool reserve)
    {
        setHeisenbergGrabbing(!reserve);
        if (!_major) {
            return;
        }
        const auto slots = slotsOf(_major);
        if (!reserve) {
            if (_reserved) {
                reinterpret_cast<ReleaseReservation>(_grab[slots.release])(_owner);
                _reserved = false;
                logger::debug("ROCK: the offhand given back");
            }
            return;
        }
        // a lease ROCK dropped (its world rebuilt) is taken again
        auto status = _reserved ? request(slots.renew) : STATUS_NOT_CONNECTED;
        if (status != STATUS_OK) {
            status = request(slots.acquire);
        }
        if (status == STATUS_OK && !_reserved) {
            logger::debug("ROCK: the offhand reserved for the reload");
        }
        _reserved = status == STATUS_OK;
        if (!_reserved && !_refusalLogged) {
            _refusalLogged = true;
            logger::info("ROCK: the offhand isn't reserved (status {}); tried again every frame of a reload", status);
        }
    }
}
