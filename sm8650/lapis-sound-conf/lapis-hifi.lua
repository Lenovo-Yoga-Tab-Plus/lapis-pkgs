-- SPDX-License-Identifier: MIT
-- The lapis card enumerates Off and pro-audio before the HiFi profiles
-- exist. WirePlumber commits Off, then the HiFi profiles show up and
-- nothing selects them. When that happens, pick the HiFi profile.

cutils = require ("common-utils")
log = Log.open_topic ("s-device")

SimpleEventHook {
  name = "device/lapis-hifi",
  after = "device/find-best-profile",
  before = "device/apply-profile",
  interests = {
    EventInterest {
      Constraint { "event.type", "=", "select-profile" },
    },
  },
  execute = function (event)
    local device = event:get_subject ()
    if device.properties["device.name"] ~= "alsa_card.platform-sound" then
      return
    end

    local selected = event:get_data ("selected-profile")
    if selected and selected.name ~= "off" then
      return
    end

    local active = nil
    for p in device:iterate_params ("Profile") do
      active = cutils.parseParam (p, "Profile")
      if active then
        break
      end
    end
    if active and active.name ~= "off" then
      return
    end

    local best = nil
    for p in device:iterate_params ("EnumProfile") do
      local profile = cutils.parseParam (p, "EnumProfile")
      if profile and profile.available ~= "no" and
          string.sub (profile.name, 1, 4) == "HiFi" then
        if best == nil or (profile.priority or 0) > (best.priority or 0) then
          best = profile
        end
      end
    end
    if not best then
      return
    end

    log:info (device, "selecting " .. best.name .. " instead of Off")
    event:set_data ("selected-profile", best)
  end
}:register ()
