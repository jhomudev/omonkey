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
console.log("UI model: 12 assertions passed")
