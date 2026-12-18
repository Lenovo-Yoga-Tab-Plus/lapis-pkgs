-- Run the actual device and node callbacks with fake SPA objects.
local f = assert(io.open(arg[1]))
local source = f:read("*a")
f:close()
assert(load(assert(source:match("(function nonempty.-)function applyDefaultDeviceProperties"))))()
assert(load(assert(source:match("(function createNode.-)function prepareDevice"))))()
local function noop() end
Features = {ALL = 1}
SPLIT_PCM_PARENT_OFFSET, SPLIT_PCM_OFFSET = 256, 512
id_name_table, node_names_table = {}, {}
log = {info = noop}
config = {}
Core = {get_vm_type = noop}
JsonUtils = {match_rules_update_properties = function(_, p) return p end}
cutils = {parseBool = noop}
function Node() return {activate = noop} end
local device, active
function SpaDevice(_, properties)
  device = {properties = properties, ["bound-id"] = 7,
    connect = function(self, signal, callback) self[signal] = callback end,
    activate = function(self, _, callback) self.ready = callback end,
    set_managed_pending = noop, store_managed_object = noop}
  return device
end
local parent = {set_managed_pending = noop,
  store_managed_object = function(_, _, d) active = d end}
local function add()
  createDevice(parent, 1, "alsa", {["device.name"] = "alsa_card.test"})
  device.properties["spa.object.id"] = nil
  device["create-object"](device, 5, "node", "test", {
    ["node.name"] = "speaker", ["node.description"] = "Speaker",
    ["node.nick"] = "Speaker"})
  assert(id_name_table[1][5] == "speaker" and node_names_table.speaker)
  return device
end
local old = add()
old.properties["spa.object.id"] = "999"
old["object-removed"](old, 5)
assert(not node_names_table.speaker)
removeDevice(parent, 1)
local new = add()
new.ready(new)
old.ready(old)
old["object-removed"](old, 5)
old["create-object"](old, 5)
assert(active == new and id_name_table[1][5] == "speaker")
removeDevice(parent, 1)
new["object-removed"](new, 5)
assert(next(node_names_table) == nil)
