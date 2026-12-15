.pragma library

function accentInk(r, g, b) {
  var channels = [r, g, b].map(function(c) {
    return c <= 0.04045 ? c / 12.92 : Math.pow((c + 0.055) / 1.055, 2.4)
  })
  var luminance = channels[0] * 0.2126 + channels[1] * 0.7152 + channels[2] * 0.0722
  return luminance > 0.179 ? "#000000" : "#ffffff"
}

function parse(text) {
  try {
    var value = JSON.parse(text)
    if (!value || typeof value.enabled !== "boolean" || !Array.isArray(value.packs))
      return null
    return value
  } catch (_) { return null }
}

// Omarchy-owned controls can contain AutoText labels; escape at that boundary.
function plainLabel(value) {
  return String(value).replace(/&/g, "&amp;").replace(/</g, "&lt;").replace(/>/g, "&gt;")
}

function installed(state) {
  return (state.packs || []).filter(function(pack) { return pack.installed === true })
    .map(function(pack) { return { value: pack.id, label: plainLabel(pack.name) } })
}

function available(state) {
  return (state.packs || []).filter(function(pack) {
    return pack.installed === false || pack.upgradeAvailable === true
  })
}

function imported(state) {
  return installed({ packs: (state.packs || []).filter(function(pack) {
    return pack.imported === true
  }) })
}

function pack(state, id) {
  return (state.packs || []).find(function(item) { return item.id === id }) || null
}

function keyboards(state, allLabel, missingLabel) {
  var options = [{ value: "all", label: plainLabel(allLabel) }]
  var devices = state.keyboardDevices || []
  devices.forEach(function(device) {
    options.push({ value: device.id, label: plainLabel(device.name) })
  })
  var selected = state.keyboardSelection || "all"
  if (!options.some(function(option) { return option.value === selected }))
    options.push({ value: selected, label: plainLabel(missingLabel) })
  return options
}

function isFavorite(state, id) {
  return (state.favorites || []).indexOf(id) !== -1
}

function favoritePacks(state) {
  return (state.favorites || []).map(function(id) { return pack(state, id) })
    .filter(function(item) { return item && item.installed === true })
}

function searchPacks(state, query, favoritesOnly) {
  var term = String(query || "").trim().toLocaleLowerCase()
  return (state.packs || []).filter(function(item) {
    return item.installed === true && (!favoritesOnly || isFavorite(state, item.id))
      && String(item.name || "").toLocaleLowerCase().indexOf(term) !== -1
  })
}

// Return one advisory, not a device probe. The daemon reports input errors as
// text, so recognize only its specific messages, never a substring of an error.
function soundDiagnostic(connected, state) {
  if (!connected) return "serviceUnavailable"
  if (state.paused === true)
    return state.pauseReason === "locked" ? "paused" : "lockUnknown"
  if (state.captureActive === false) {
    if (state.error === "Keyboard access denied. Grant read access to keyboard input devices, then sign in again.")
      return "diagDenied"
    if (state.error === "No readable keyboard found. Connect a keyboard and try again.")
      return "diagNoReadable"
  }
  if (state.enabled === false) return "off"
  if (state.volume === 0) return "diagMuted"
  if (state.captureActive === false && state.keyboardSelection && state.keyboardSelection !== "all"
      && Array.isArray(state.keyboardDevices)
      && !state.keyboardDevices.some(function(device) { return device.id === state.keyboardSelection }))
    return "diagNotListed"
  if (state.ready === false) return "audioIdle"
  if (state.captureActive === false) return "diagInactive"
  if (state.enabled === true && state.paused === false && state.ready === true && state.captureActive === true)
    return "diagListening"
  return "diagUnknown"
}

function revealPosition(current, viewport, content, top, height) {
  var target = current
  if (top < current || height > viewport) target = top
  else if (top + height > current + viewport) target = top + height - viewport
  return Math.max(0, Math.min(Math.max(0, content - viewport), target))
}
