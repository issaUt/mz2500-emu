#pragma once
#include <SDL.h>
#include <algorithm>
#include <array>
#include <string>
#include <string_view>
#include "devices/joystick_port.h"

class SdlJoysticks {
public:
    void initialize(bool available)
    {
        initialized = available;
        if (available) restore_devices();
    }
    void close()
    {
        for (auto& port : ports) port.close();
    }
    void handle(const SDL_Event& event)
    {
        if (initialized && (event.type == SDL_JOYDEVICEADDED || event.type == SDL_JOYDEVICEREMOVED))
            restore_devices();
    }
    unsigned buttons(unsigned player) const { return enabled ? ports[player].buttons : 0; }
    SDL_JoystickID device_selection(unsigned player) const { return selected[player]; }
    bool select_device(unsigned player, SDL_JoystickID id)
    {
        if (!initialized || (id >= 0 && id == selected[1 - player])) return false;
        auto key = id == automatic ? "auto" : id == disconnected ? "off" : device_key(id);
        if (key.empty()) return false;
        preferences[player] = std::move(key);
        selected[player] = id;
        refresh();
        return true;
    }
    static constexpr SDL_JoystickID automatic = -1;
    static constexpr SDL_JoystickID disconnected = -2;
    std::array<std::string, 2> preferences{"auto", "auto"};
    const char* assignment(unsigned player) const
    {
        if (selected[player] == automatic) return "Auto";
        if (selected[player] == disconnected) return "Off";
        return "Manual";
    }
    const char* name(unsigned player) const
    {
        const auto& port = ports[player];
        const auto* label = port.joystick ? SDL_JoystickName(port.joystick) : nullptr;
        return label ? label : "Not connected";
    }
    void update(bool focused)
    {
        constexpr int dead_zone = 12000;
        for (auto& port : ports) {
            port.buttons = 0;
            if (!enabled || !focused || !port.joystick || !SDL_JoystickGetAttached(port.joystick)) continue;
            int x, y;
            unsigned hat = SDL_HAT_CENTERED;
            bool trigger1, trigger2;
            if (port.controller) {
                const auto button = [&](SDL_GameControllerButton key) {
                    return SDL_GameControllerGetButton(port.controller, key) != 0;
                };
                x = SDL_GameControllerGetAxis(port.controller, SDL_CONTROLLER_AXIS_LEFTX);
                y = SDL_GameControllerGetAxis(port.controller, SDL_CONTROLLER_AXIS_LEFTY);
                if (button(SDL_CONTROLLER_BUTTON_DPAD_UP)) hat |= SDL_HAT_UP;
                if (button(SDL_CONTROLLER_BUTTON_DPAD_DOWN)) hat |= SDL_HAT_DOWN;
                if (button(SDL_CONTROLLER_BUTTON_DPAD_LEFT)) hat |= SDL_HAT_LEFT;
                if (button(SDL_CONTROLLER_BUTTON_DPAD_RIGHT)) hat |= SDL_HAT_RIGHT;
                trigger1 = button(SDL_CONTROLLER_BUTTON_A);
                trigger2 = button(SDL_CONTROLLER_BUTTON_B);
            } else {
                const auto axes = SDL_JoystickNumAxes(port.joystick);
                x = axes > 0 ? SDL_JoystickGetAxis(port.joystick, 0) : 0;
                y = axes > 1 ? SDL_JoystickGetAxis(port.joystick, 1) : 0;
                if (SDL_JoystickNumHats(port.joystick) > 0) hat = SDL_JoystickGetHat(port.joystick, 0);
                const auto count = SDL_JoystickNumButtons(port.joystick);
                trigger1 = count > 0 && SDL_JoystickGetButton(port.joystick, 0) != 0;
                trigger2 = count > 1 && SDL_JoystickGetButton(port.joystick, 1) != 0;
            }
            if (y < -dead_zone || (hat & SDL_HAT_UP)) port.buttons |= MzJoyUp;
            if (y >  dead_zone || (hat & SDL_HAT_DOWN)) port.buttons |= MzJoyDown;
            if (x < -dead_zone || (hat & SDL_HAT_LEFT)) port.buttons |= MzJoyLeft;
            if (x >  dead_zone || (hat & SDL_HAT_RIGHT)) port.buttons |= MzJoyRight;
            if (trigger1) port.buttons |= MzJoyTriggerA;
            if (trigger2) port.buttons |= MzJoyTriggerB;
        }
    }
    bool enabled = true;

private:
    static std::string device_key(SDL_JoystickID id)
    {
        for (int index = 0; index < SDL_NumJoysticks(); ++index) {
            char guid[33]{};
            SDL_JoystickGetGUIDString(SDL_JoystickGetDeviceGUID(index), guid, sizeof(guid));
            if (SDL_JoystickGetDeviceInstanceID(index) != id) continue;
            unsigned occurrence = 0;
            for (int prior = 0; prior < index; ++prior) {
                char previous[33]{};
                SDL_JoystickGetGUIDString(SDL_JoystickGetDeviceGUID(prior), previous, sizeof(previous));
                if (std::string_view(previous) == guid) ++occurrence;
            }
            return std::string(guid) + ":" + std::to_string(occurrence);
        }
        return {};
    }

    void restore_devices()
    {
        for (unsigned player = 0; player < ports.size(); ++player) {
            const auto& key = preferences[player];
            if (key == "auto") selected[player] = automatic;
            else if (selected[player] < 0 || !ports[player].joystick ||
                !SDL_JoystickGetAttached(ports[player].joystick)) {
                selected[player] = disconnected;
                if (key == "off") continue;
                for (int index = 0; index < SDL_NumJoysticks(); ++index) {
                    const auto id = SDL_JoystickGetDeviceInstanceID(index);
                    if (id >= 0 && id != selected[1 - player] && device_key(id) == key) {
                        selected[player] = id;
                        break;
                    }
                }
            }
        }
        refresh();
    }
    struct Port {
        SDL_GameController* controller = nullptr;
        SDL_Joystick* joystick = nullptr;
        unsigned buttons = 0;

        void close()
        {
            if (controller) SDL_GameControllerClose(controller);
            else if (joystick) SDL_JoystickClose(joystick);
            *this = {};
        }
    };
    void refresh()
    {
        for (unsigned player = 0; player < ports.size(); ++player) {
            auto& port = ports[player];
            if (!port.joystick) continue;
            const auto id = SDL_JoystickInstanceID(port.joystick);
            if (!SDL_JoystickGetAttached(port.joystick) ||
                (selected[player] != automatic && selected[player] != id) ||
                selected[1 - player] == id) port.close();
        }
        const auto open = [](Port& slot, int index) {
            if (SDL_IsGameController(index)) slot.controller = SDL_GameControllerOpen(index);
            slot.joystick = slot.controller ? SDL_GameControllerGetJoystick(slot.controller) : SDL_JoystickOpen(index);
        };
        const auto devices = SDL_NumJoysticks();
        for (int index = 0; index < devices; ++index) {
            const auto id = SDL_JoystickGetDeviceInstanceID(index);
            if (id < 0) continue;
            for (unsigned player = 0; player < ports.size(); ++player)
                if (selected[player] == id && !ports[player].joystick) open(ports[player], index);
        }
        for (int index = 0; index < devices; ++index) {
            const auto id = SDL_JoystickGetDeviceInstanceID(index);
            if (id < 0 || id == selected[0] || id == selected[1]) continue;
            for (unsigned player = 0; player < ports.size(); ++player) {
                auto& port = ports[player];
                if (selected[player] != automatic || port.joystick) continue;
                const auto& other = ports[1 - player];
                if (other.joystick && SDL_JoystickInstanceID(other.joystick) == id) break;
                open(port, index);
                if (port.joystick) break;
            }
        }
    }
    std::array<Port, 2> ports{};
    std::array<SDL_JoystickID, 2> selected{automatic, automatic};
    bool initialized = false;
};
