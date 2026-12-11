const fs = require("node:fs")
const vm = require("node:vm")
const assert = require("node:assert/strict")
const model = vm.createContext({})
vm.runInContext(fs.readFileSync("Model.js", "utf8").replace(".pragma library", ""), model)
assert.equal(model.parse("not json"), null)
assert.equal(model.parse('{"ok":false,"error":"offline"}'), null)
const state = model.parse(JSON.stringify({
  enabled: false,
  packs: [
    { id: "soft", name: '<img src="https://example.invalid/tracker">', installed: true },
    { id: "click", name: "Click", installed: false }
  ]
}))
const label = model.installed(state)[0].label
assert(!label.includes("<"))
assert(label.includes("&lt;img"))
assert.equal(model.available(state)[0].id, "click")
assert.equal(model.available({ packs: [
  { id: "old", installed: true, upgradeAvailable: true },
  { id: "new", installed: true, upgradeAvailable: false }
] })[0].id, "old")
assert.equal(model.plainLabel("<b>A&B</b>"), "&lt;b&gt;A&amp;B&lt;/b&gt;")
assert.equal(model.accentInk(1, 1, 1), "#000000")
assert.equal(model.accentInk(0, 0, 0), "#ffffff")
assert.equal(model.accentInk(0, 0, 1), "#ffffff")
assert.equal(model.accentInk(1, 1, 0), "#000000")
const library = { packs: [
  { id: "builtin", installed: true },
  { id: "custom-a", installed: true, imported: true, name: "<img src=x>" }
] }
assert.equal(model.imported(library).length, 1)
assert.equal(model.imported(library)[0].label, "&lt;img src=x&gt;")
assert.equal(model.pack(library, "custom-a").name, "<img src=x>")
assert.equal(model.pack(library, "missing"), null)
const devices = model.keyboards({
  keyboardDevices: [{ id: "by-id/a-event-kbd", name: "<img src=x>" }],
  keyboardSelection: "by-id/missing-event-kbd"
}, "All keyboards", "Unavailable <keyboard>")
assert.equal(devices.length, 3)
assert.equal(devices[0].value, "all")
assert.equal(devices[1].label, "&lt;img src=x&gt;")
assert.equal(devices[2].label, "Unavailable &lt;keyboard&gt;")
library.favorites = ["custom-a", "missing"]
assert.equal(model.isFavorite(library, "custom-a"), true)
assert.equal(model.isFavorite(library, "builtin"), false)
assert.equal(model.favoritePacks(library).length, 1)
assert.equal(model.searchPacks(library, " IMG ", false).length, 1)
assert.equal(model.searchPacks(library, "missing", false).length, 0)
assert.equal(model.searchPacks(library, "", true).length, 1)
assert.equal(model.searchPacks({}, "", false).length, 0)
assert.equal(model.revealPosition(0, 200, 600, 250, 40), 90)
assert.equal(model.revealPosition(100, 200, 600, 50, 40), 50)
assert.equal(model.revealPosition(100, 200, 600, 150, 40), 100)
assert.equal(model.revealPosition(0, 200, 600, 550, 80), 400)
assert.equal(model.revealPosition(0, 200, 100, 80, 40), 0)
assert.equal(model.revealPosition(0, 200, 600, 100, 250), 100)
console.log("UI model: 33 assertions passed")
