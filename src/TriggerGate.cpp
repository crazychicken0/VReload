#include "TriggerGate.h"

#include "Config.h"
#include "core/game/PlayerNodes.h"
#include "vr/input/VRControllersSuppressor.h"

namespace
{
    // the owner key of the trigger held back until its pull point
    constexpr std::string_view SUPPRESS_KEY = "VReload_TriggerPull";
}

namespace vreload
{
    void TriggerGate::onFrameUpdate(const AmmoSnapshot& snap, const bool inControl)
    {
        _status.on = g_config.triggerPull;
        _status.hairTrigger = snap.hairTrigger;
        _status.pullPoint = snap.hairTrigger ? g_config.hairTriggerPull : g_config.fullPull;
        // the framework reads through every suppression, its own included
        _status.pull = input::controllers().getAxisValue(input::Hand::Primary, input::Axis::Trigger).x;
        watchGamePress(snap);

        _status.gating = _status.on && inControl && snap.hasWeapon && snap.isGun && game::isWeaponDrawn();
        if (!_status.gating) {
            _pull.reset();
            _status.blocked = false;
            input::suppressor().release(SUPPRESS_KEY);
            _pulledThisFrame = input::controllers().isPressed(input::Hand::Primary, vr::k_EButton_SteamVR_Trigger);
            return;
        }

        _status.blocked = !_pull.update(_status.pull, _status.pullPoint);
        _pulledThisFrame = _pull.justPulled();
        // asked again every frame: it costs a lookup, and the framework drops every suppression on a load
        if (_status.blocked) {
            input::suppressor().suppress(SUPPRESS_KEY, input::Hand::Primary, vr::k_EButton_SteamVR_Trigger);
        } else {
            input::suppressor().release(SUPPRESS_KEY);
        }
    }

    void TriggerGate::release()
    {
        input::suppressor().release(SUPPRESS_KEY);
        _pull.reset();
        _pulledThisFrame = false;
        _status.gating = false;
        _status.blocked = false;
        _weaponFormId = 0;
    }

    void TriggerGate::watchGamePress(const AmmoSnapshot& snap)
    {
        const bool down = input::controllers().isPressHeldDown(input::Hand::Primary, vr::k_EButton_SteamVR_Trigger);
        if (down && !_buttonDown) {
            _status.gameSawPressAt = _status.pull;
            _pressedFrom = _lastPull;
        }
        _buttonDown = down;
        _lastPull = _status.pull;

        // a round gone from the same gun with the trigger pulled: a shot
        const bool shot = snap.isGun && snap.weaponFormId == _weaponFormId && snap.ammoCount < _ammoCount && _status.pull > 0.05f;
        _weaponFormId = snap.weaponFormId;
        _ammoCount = snap.ammoCount;
        if (!shot || _shotLogged) {
            return;
        }
        _shotLogged = true;
        if (down && _status.gameSawPressAt) {
            logger::info("Trigger pull: first shot at a pull of {:.2f}; the controller's trigger button went down between {:.2f} and {:.2f} (pull point {:.2f}, {})",
                _status.pull,
                _pressedFrom,
                *_status.gameSawPressAt,
                _status.pullPoint,
                _status.on ? "on" : "off");
        } else {
            logger::info("Trigger pull: first shot at a pull of {:.2f} with the controller's trigger button not down (pull point {:.2f}, {})",
                _status.pull,
                _status.pullPoint,
                _status.on ? "on" : "off");
        }
    }
}
