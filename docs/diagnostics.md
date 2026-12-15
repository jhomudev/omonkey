# Why no sound?

Open **Sound settings → Why no sound?** for a hint based on the panel’s latest daemon status. If the service is unavailable, the hint ignores the last connected snapshot. A lock pause is distinct from a pause while Omonkey waits for the compositor’s lock state.

- **Keyboard:** A selected keyboard missing from the list is not proof it was unplugged. Check the connection or change the selection. An empty list under **All keyboards** does not prove capture is impossible. Only an explicit access-denied report prompts a permissions check; inactive capture on its own has no known cause.
- **Playback:** Check whether sounds are enabled and Omonkey’s volume is above zero. An inactive audio stream is not proof of a broken audio server. If capture and audio are active but you hear nothing, check your system’s output device and volume; the panel cannot test what reaches your speakers.

The hint reads existing status only. It does not open input devices, request a test keystroke, record keys, play a test sound, or change settings.
