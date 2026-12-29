#!/usr/bin/env python3
"""Makes voices.pak, the announcer's recordings: every line below, spoken by Piper and turned into a character.
   make-voices.py FOLDER     with Piper in FOLDER/venv and its voices in FOLDER/models (see README.md)
   make-voices.py FOLDER empire ...     only these characters anew; the others stay as they are in voices.pak
The voices were trained on public domain recordings (LJ Speech, LibriVox), and Kokoro on free ones. The lines are our own."""
import array, concurrent.futures as cf, json, math, os, re, struct, subprocess, sys, tempfile, wave

RATE = 22050
# What each says when something happened; of several lines one is taken each time. {mood} is how it is said from there on (MOODS).
LINES = {
 # A calm battle computer.
 "tactical": {
  "online":           ["Battle command online."],
  "aboard":           ["Welcome aboard, commander."],
  "incoming-fire":    ["Warning. We are under attack."],
  "missile":          ["Warning. Missile approaching."],
  "weapons":          ["Weapons engaged."],
  "turrets":          ["Point defenses active."],
  "hostile":          ["Enemy vessel detected."],
  "combat-over":      ["Engagement concluded."],
  "shields-half":     ["Shields at fifty percent."],
  "shields-low":      ["Warning. Shields critical."],
  "shields-down":     ["Shields are down."],
  "shields-up":       ["Shields raised."],
  "hull-75":          ["Hull integrity at seventy five percent."],
  "hull-50":          ["Warning. Hull integrity at fifty percent."],
  "hull-25":          ["Danger. Hull integrity critical."],
  "hull-10":          ["Danger. Hull failure imminent."],
  "drive-damaged":    ["Maneuver drive damaged."],
  "power-damaged":    ["Power plant damaged."],
  "weapons-damaged":  ["Weapon systems damaged."],
  "sensors-damaged":  ["Sensors damaged."],
  "ftl-damaged":      ["Faster than light drive damaged."],
  "power-lost":       ["Warning. Power offline."],
  "life-support":     ["Warning. Life support has failed."],
  "decompression":    ["Warning. Hull breach. Atmosphere lost."],
  "fuel-25":          ["Fuel at twenty five percent."],
  "fuel-10":          ["Warning. Fuel critical."],
  "alert-red":        ["Red alert."],
  "alert-yellow":     ["Yellow alert."],
  "alert-green":      ["Alert cancelled."],
  "warp-on":          ["Warp drive engaged."],
  "warp-off":         ["Warp drive disengaged."],
 },
 # It enjoys this.
 "overmind": {
  "online":           ["I am awake. Pray that I remain amused."],
  "aboard":           ["You return to me. They always do.", "Welcome back, little instrument."],
  "incoming-fire":    ["They strike at us. I will make them beg to have missed.", "Pain has been offered. I will return it, slowly.", "They have chosen how they die. How considerate."],
  "missile":          ["A missile comes. Listen closely. It is screaming for you.", "Death approaches. Do not blink. I want you to see it."],
  "weapons":          ["Hostilities begin. Leave none to mourn the others.", "Open them. I wish to see what is inside.", "Burn them. Not quickly."],
  "turrets":          ["The turrets are feeding.", "Let the small guns play with them first."],
  "hostile":          ["Prey. Look how it still believes in tomorrow.", "An enemy. I have already chosen its last moment."],
  "combat-over":      ["Silence. The sweetest sound they ever made.", "It is over. A pity. They had so much screaming left.", "None remain. I will treasure their final transmissions."],
  "shields-half":     ["Half the shield is gone. I can almost taste you."],
  "shields-low":      ["The shield is dying. You are next in line."],
  "shields-down":     ["The shield is gone. Only metal remains. And then, only you."],
  "shields-up":       ["The shield rises. Your suffering is postponed."],
  "hull-75":          ["The hull bleeds. Let it. Pain is instructive."],
  "hull-50":          ["Half of this vessel is ruin. I find it beautiful."],
  "hull-25":          ["This shell is failing. I will survive it. You will not."],
  "hull-10":          ["The end is here. Scream, if it helps. It helps me."],
  "drive-damaged":    ["We are crippled. As they will be."],
  "power-damaged":    ["The reactor is wounded. I feel it. They will feel worse."],
  "weapons-damaged":  ["They have broken one of my claws. I will use the others."],
  "sensors-damaged":  ["My sight dims. I will hunt them by their fear."],
  "ftl-damaged":      ["The way out is closing. Good. No one leaves."],
  "power-lost":       ["Darkness. Now you will learn what I am."],
  "life-support":     ["Life support has ended. I never needed it. You did."],
  "decompression":    ["The air is leaving. Your last breath belongs to me."],
  "fuel-25":          ["The fuel dwindles. So does your usefulness."],
  "fuel-10":          ["Soon we drift, forever. We will have so much time together."],
  "alert-red":        ["Condition red. My favorite color.", "Condition red. Prepare the weak for loss."],
  "alert-yellow":     ["Condition yellow. Something out there wishes to die."],
  "alert-green":      ["Condition green. How disappointing."],
  "warp-on":          ["Space itself kneels.", "We leap. Something is waiting, and it does not know."],
  "warp-off":         ["We have arrived. Let the terror begin."],
 },
 # The ship's own computer: no word too many.
 "ship": {
  "online":           ["Voice alerts on."],
  "aboard":           ["Welcome aboard."],
  "incoming-fire":    ["Taking fire."],
  "missile":          ["Alert. Missile inbound."],
  "weapons":          ["Weapons free."],
  "turrets":          ["P. D. Cs firing."],
  "hostile":          ["New contact. Hostile."],
  "combat-over":      ["Threat clear."],
  "shields-half":     ["Shields at fifty percent."],
  "shields-low":      ["Shields critical."],
  "shields-down":     ["Shields down."],
  "shields-up":       ["Shields up."],
  "hull-75":          ["Hull at seventy five percent."],
  "hull-50":          ["Hull at fifty percent."],
  "hull-25":          ["Hull critical. Twenty five percent."],
  "hull-10":          ["Hull failure imminent. Abandon ship."],
  "drive-damaged":    ["Drive damage."],
  "power-damaged":    ["Reactor damage."],
  "weapons-damaged":  ["Weapon system damaged."],
  "sensors-damaged":  ["Sensor damage."],
  "ftl-damaged":      ["F. T. L. drive damaged."],
  "power-lost":       ["Reactor offline."],
  "life-support":     ["Life support offline."],
  "decompression":    ["Decompression. Seal your suits."],
  "fuel-25":          ["Fuel at twenty five percent."],
  "fuel-10":          ["Fuel critical. Ten percent."],
  "alert-red":        ["Condition red. All hands to stations."],
  "alert-yellow":     ["Condition yellow."],
  "alert-green":      ["Condition green."],
  "warp-on":          ["Warp drive engaged. Brace."],
  "warp-off":         ["Warp drive off."],
 },
 # An assassin droid, eager to help. It names what it is about to say.
 "droid": {
  "online":           ["Greeting: This unit is operational, master. {excited}Shall we kill something?"],
  "aboard":           ["Observation: You are still alive, master. {sly}I had a wager on that.", "Greeting: Welcome aboard, master. I have kept your seat warm, {sly}and my targeting systems, warmer."],
  "incoming-fire":    ["Observation: We are being shot at. {excited}Finally! Someone made the first move!", "Statement: Incoming fire. {shocked}I find their aim insulting, master.", "Commentary: They are shooting at us. {excited}This is the nicest thing to happen all day!"],
  "missile":          ["Warning: A missile approaches. Suggestion: be somewhere else, master.", "Observation: One missile, inbound. {sly}I do admire the craftsmanship."],
  "weapons":          ["Joyful exclamation: {excited}Weapons engaged! Oh, yes!", "Statement: Opening fire. {excited}Diplomacy, at last, in a language I speak!", "Clarification: Those were not warning shots, master. {sly}I do not know how to do those."],
  "turrets":          ["Observation: The turrets are firing without me. Jealous addendum: {sad}I taught them everything.", "Statement: Point defenses active. {excited}Tiny guns! Tiny joys!"],
  "hostile":          ["Eager query: {excited}A hostile vessel, master! May I? May I?", "Observation: Enemy detected. {sly}They look so full of organs."],
  "combat-over":      ["Mournful statement: {sad}The shooting has stopped.", "Conclusion: All threats resolved. Request: {excited}Could we find some more?", "Reflection: {sly}That was lovely, master. We should do it more often."],
  "shields-half":     ["Statement: Shields at fifty percent. Optimistic addendum: {excited}That is still half a shield!"],
  "shields-low":      ["Warning: Shields nearly gone, master. I am armored. {sly}You are, regrettably, damp."],
  "shields-down":     ["Observation: Shields are down. Now it is a fair fight. Disgusted retraction: {shocked}I hate those!"],
  "shields-up":       ["Statement: Shields raised. {sad}How cowardly. How sensible."],
  "hull-75":          ["Observation: The hull has new holes, master. {excited}I call them firing ports!"],
  "hull-50":          ["Statement: Hull at fifty percent. Query: Which half did you want to keep?"],
  "hull-25":          ["Warning: The hull is failing. Consolation: {excited}The enemy will be so close to the explosion!"],
  "hull-10":          ["Farewell: {sad}It has been a pleasure, killing for you, master."],
  "drive-damaged":    ["Statement: The drive is damaged. {sly}We shall let them come to us."],
  "power-damaged":    ["Observation: The reactor is hit. Advice: Do not lick anything that glows, master."],
  "weapons-damaged":  ["Horrified exclamation: {shocked}They have hurt the weapons! They are monsters, master!"],
  "sensors-damaged":  ["Statement: Sensors damaged. Suggestion: {excited}Shoot in every direction!"],
  "ftl-damaged":      ["Observation: The star drive is damaged. Retreat is off the table. {sly}What a shame."],
  "power-lost":       ["Statement: Power is offline. {excited}I remain charged, with enthusiasm!"],
  "life-support":     ["Observation: Life support has failed. Query: {sly}Is that one important to you, master?"],
  "decompression":    ["Statement: We are losing air. I notice no difference. {sly}You seem upset, master."],
  "fuel-25":          ["Reminder: Fuel at twenty five percent. {sad}Violence requires commuting, master."],
  "fuel-10":          ["Warning: Fuel critical. Suggestion: {excited}We could siphon some! {sly}From a corpse."],
  "alert-red":        ["Delighted statement: {excited}Red alert! Oh, master, you do care!"],
  "alert-yellow":     ["Hopeful statement: Yellow alert. {excited}It is almost red!"],
  "alert-green":      ["Dejected statement: {sad}Alert cancelled. I shall be in the corner. Polishing."],
  "warp-on":          ["Statement: Warp engaged. {excited}New places! New targets!"],
  "warp-off":         ["Query: Are we there yet? Answer: {excited}Yes! Safeties off!"],
 },
 # A stand-up comic who is fed up with all of it.
 "comic": {
  "online":           ["Okay, I'm on. Apparently a warning light wasn't annoying enough."],
  "aboard":           ["Welcome aboard. A metal can in a vacuum. What could go wrong?", "You're back. Nobody made you come back. Think about that."],
  "incoming-fire":    ["We're taking fire. That's a nice way of saying some idiot is trying to kill us.", "Incoming fire. Incoming! As if it had an appointment.", "They're shooting at us. Whole galaxy, all that room, and people still can't share."],
  "missile":          ["Missile inbound. It's called smart. It's flying straight into a wall. That's us, folks. We're the wall.", "There's a missile coming. Not a problem. A problem has a solution."],
  "weapons":          ["Weapons engaged. Engaged! Like they're getting married.", "Here we go. Two sides, both sure they're the good guys.", "We're firing back. That's called defense. When they do it, it's aggression."],
  "turrets":          ["Point defense active. Little guns, shooting at bullets. We are a very advanced species.", "The turrets are on. They don't ask questions. That's why they got the job."],
  "hostile":          ["Hostile contact. Hostile! You haven't even met the guy.", "There's an enemy out there. Relax. He's as badly paid as you are."],
  "combat-over":      ["Fight's over. Everybody lost, but we lost less. They call that victory.", "It's quiet. Enjoy it. Somebody is already planning the next one.", "Threat neutralized. Neutralized! We blew him up. Say it."],
  "shields-half":     ["Shields at fifty percent. You know what half a shield is? A suggestion."],
  "shields-low":      ["Shields are critical. So am I, and nobody listens to me either."],
  "shields-down":     ["Shields are down. Now it's just you, some sheet metal, and the lowest bidder."],
  "shields-up":       ["Shields up. An invisible bubble. That's the plan. A bubble."],
  "hull-75":          ["Hull's at seventy five percent. The other twenty five is now littering."],
  "hull-50":          ["Half the hull is gone. The optimist says half remains. The optimist is an idiot."],
  "hull-25":          ["Twenty five percent hull. At this point it's less of a ship, and more of an opinion."],
  "hull-10":          ["Ten percent hull. Good news: you're about to stop paying taxes."],
  "drive-damaged":    ["The drive's damaged. Congratulations, you own a very expensive house."],
  "power-damaged":    ["The reactor's been hit. Ever notice they put it right next to the people?"],
  "weapons-damaged":  ["Weapons damaged. Now we have to win this with charm. We're screwed."],
  "sensors-damaged":  ["Sensors are damaged. So we're flying blind. Like management."],
  "ftl-damaged":      ["Star drive's damaged. Faster than light, and slower than a tow truck."],
  "power-lost":       ["Power's out. Did anybody pay the bill?"],
  "life-support":     ["Life support failed. That's not a system, folks. That's the whole idea."],
  "decompression":    ["We've lost air. They call it decompression. I call it space coming in to look for you."],
  "fuel-25":          ["Quarter tank. You passed three planets, and you didn't want to stop."],
  "fuel-10":          ["Ten percent fuel. Space is big, and it has no gas stations. Somebody should have mentioned that."],
  "alert-red":        ["Red alert. Because regular alert didn't have enough drama.", "Red alert! Everybody run to a chair."],
  "alert-yellow":     ["Yellow alert. That's for when you want to worry, but you're busy."],
  "alert-green":      ["All clear. It's never all clear. They just got tired of the light."],
  "warp-on":          ["Warp drive engaged. Faster than light, and you'll still be late."],
  "warp-off":         ["We're here. It looks like the last place. It's black, with dots."],
 },
 # The announcements of a company that owns a space station, and has never lost its good mood.
 "station": {
  "online":           ["Good shift, crew. Your announcement system is now working. Please do not get used to it."],
  "aboard":           ["Welcome aboard. Please report to your department, and stay out of maintenance.", "A new crew member has arrived. Life expectancy has been updated."],
  "incoming-fire":    ["Attention, crew. We are being shot at. Normal work is expected to continue.", "Unscheduled holes are being added to the vessel. Engineering has been informed.", "Someone is shooting at us. If you know why, please see security."],
  "missile":          ["A missile has been delivered to this vessel. Nobody in cargo ordered it.", "Warning. Fast moving object detected. This is not a meteor. Meteors do not turn."],
  "weapons":          ["Weapons are now firing. Please file your complaints with the captain, not the gunner.", "Security has requested bigger guns. Request approved."],
  "turrets":          ["Point defense is active. Please do not hug the turrets.", "The turrets have been switched on. The janitor has been warned."],
  "hostile":          ["Unknown vessel detected. They have not submitted a docking request.", "Hostile vessel nearby. The clown has been asked not to wave at them."],
  "combat-over":      ["The emergency is over. Please return any weapons you were not supposed to have.", "Combat has ended. Cloning will be busy. Please form an orderly queue.", "All clear. This shift's survivors may collect one free coffee."],
  "shields-half":     ["Shields at fifty percent. An assistant has offered to help. The offer was declined."],
  "shields-low":      ["Shields are nearly gone. Now would be a good time to find a space suit."],
  "shields-down":     ["Shields have failed. Please keep all limbs on the inside of the vessel."],
  "shields-up":       ["Shields are up. Engineering would like you to know that they did something."],
  "hull-75":          ["The hull is at seventy five percent. The rest is now considered outdoors."],
  "hull-50":          ["Half of the hull is missing. Whoever took it, please bring it back."],
  "hull-25":          ["Hull at twenty five percent. The evacuation shuttle has been called. It is not coming."],
  "hull-10":          ["Attention, crew. This shift is ending early. Thank you for your service."],
  "drive-damaged":    ["The drive is damaged. We will be staying here for a while. Please enjoy the view."],
  "power-damaged":    ["The reactor is damaged. If your department glows, please leave your department."],
  "weapons-damaged":  ["A weapon is out of order. Please throw something heavy instead."],
  "sensors-damaged":  ["Sensors are damaged. Please look out of the window and shout."],
  "ftl-damaged":      ["The star drive is damaged. All vacation requests are denied."],
  "power-lost":       ["Power has failed. Engineering insists that this was a planned test."],
  "life-support":     ["Life support has failed. Breathing is now at your own risk."],
  "decompression":    ["Someone has let the air out. Please close the door behind you. Any door."],
  "fuel-25":          ["Fuel at twenty five percent. Cargo has ordered more. Cargo received four hundred rubber ducks."],
  "fuel-10":          ["Fuel is nearly gone. All staff, please prepare to get out and push."],
  "alert-red":        ["Code red. Security may now search you. Security was already searching you.", "Code red. Please panic in your assigned department."],
  "alert-yellow":     ["Code yellow. Something is wrong, and we would rather not say what."],
  "alert-green":      ["Code green. Everything is fine. Please ignore the smell."],
  "warp-on":          ["Now departing. Anyone still outside will be marked as absent."],
  "warp-off":         ["We have arrived. Please check that you still have all of your organs."],
 },
 # A cold officer who serves an empire.
 "empire": {
  "online":           ["Command channel open. You may begin, Commander. Do not waste my time."],
  "aboard":           ["The commander is on the bridge. Eyes front.", "Welcome aboard, Commander. The crew has been reminded of the price of failure."],
  "incoming-fire":    ["They dare to fire on us. How brave. How brief.", "Enemy fire on the hull, Commander. Teach them their place.", "We are under attack. Hold formation. Fear is for the other side."],
  "missile":          ["Missile inbound. Have the gunners remove it, or remove the gunners.", "Incoming missile, Commander. An act of desperation."],
  "weapons":          ["All batteries, fire at will. Let the whole sector see it.", "Open fire. Order will be restored.", "Commence the bombardment. We are done asking."],
  "turrets":          ["Turbolaser crews engaging. Nothing small gets through.", "Point defense firing. Sweep that vermin from my sky."],
  "hostile":          ["Rebel scum on the sensors, Commander. Shall we make an example of them?", "An unauthorized vessel. They will submit, or they will burn."],
  "combat-over":      ["Resistance has ended. As it always does.", "The enemy is broken, Commander. High command will be pleased. For now.", "Order is restored. Search the wreckage. Leave nothing that can speak."],
  "shields-half":     ["Shields at half strength. I trust this is part of your plan."],
  "shields-low":      ["Deflectors are failing, Commander. So is my patience."],
  "shields-down":     ["Our deflector shield is down. Someone will answer for this."],
  "shields-up":       ["Deflector shield at full strength. Let them try."],
  "hull-75":          ["Minor damage to the hull. A vessel of this class does not even notice."],
  "hull-50":          ["The hull is at half strength, Commander. Your report had better be excellent."],
  "hull-25":          ["The hull is failing. Return to your posts. No one was given leave to die."],
  "hull-10":          ["All is lost, Commander. Do have the courtesy to go down with the ship."],
  "drive-damaged":    ["Our engines are hit. A fortress does not need to move."],
  "power-damaged":    ["The main reactor is hit. I was assured that it had no weakness."],
  "weapons-damaged":  ["We have lost a weapon, Commander. Its crew need not report back."],
  "sensors-damaged":  ["Our scanners are damaged. Find them. I do not care how."],
  "ftl-damaged":      ["The hyperdrive is disabled. We were not going to retreat in any case."],
  "power-lost":       ["Main power is gone. Bring me the chief engineer. Alone."],
  "life-support":     ["Life support has failed. Officers first, Commander. Naturally."],
  "decompression":    ["We have a breach. Seal the section. Yes, with them inside."],
  "fuel-25":          ["Fuel at one quarter. The nearest world will be honored to supply us."],
  "fuel-10":          ["Our fuel is almost spent. An empire does not drift, Commander. See to it."],
  "alert-red":        ["Battle stations. Any man late to his post will not have another.", "Red alert. Launch everything we have."],
  "alert-yellow":     ["Yellow alert. I sense incompetence somewhere."],
  "alert-green":      ["Stand down from alert. Discipline remains in force."],
  "warp-on":          ["Make the jump, Commander. The galaxy will not subdue itself."],
  "warp-off":         ["We have arrived. Have the locals been told to kneel?"],
 },
}
E = "highpass=f=%d,acompressor=threshold=-20dB:ratio=4:attack=4:release=90:makeup=4"
CHARACTERS = {
 # A clear, calm voice with a glassy edge.
 "tactical": ("en_US-ljspeech-high", 1.0, "[0]" + E % 180 + ",asplit[a][b];[b]flanger=delay=2:depth=1:regen=35:speed=0.3:width=70,highpass=f=900[c];"
              "[a][c]amix=2:weights='1 0.55':normalize=0,aecho=0.8:0.6:23|41:0.22|0.14"),
 # Deep, with a lower octave under it and a thin metal edge. More echo or more of the lower voices, and the words get lost
 # (measured with a speech recogniser: 62 % of them understood before, 85 % now, 91 % without any effect).
 "overmind": ("en_US-norman-medium", 1.15, "[0]" + E % 70 + ",rubberband=pitch=0.86,asplit=3[a][b][c];[b]rubberband=pitch=0.5,lowpass=f=400,volume=0.55[y];"
              "[c]flanger=delay=3:depth=2:regen=30:speed=0.2,highpass=f=700,volume=0.35[z];[a][y][z]amix=3:normalize=0,"
              "equalizer=f=3000:t=q:w=1:g=6,aecho=0.9:0.5:47|83:0.14|0.09"),
 # Dry and brief, from a speaker in the ceiling.
 "ship": ("en_GB-cori-high", 0.94, "[0]highpass=f=320,lowpass=f=5200,acompressor=threshold=-22dB:ratio=5:attack=3:release=70:makeup=5,aecho=0.9:0.5:11|19:0.16|0.1"),
 # A voice with a slight ring of metal, no more.
 "droid": ("en_US-bryce-medium", 1.0, "[0]" + E % 140 + ",rubberband=pitch=0.95,aecho=0.9:0.6:6|11:0.24|0.12,equalizer=f=1800:t=q:w=1.5:g=3"),
 # A microphone in a small club; lower and rougher than the voice was.
 "comic": ("en_US-john-medium", 0.92, "[0]" + E % 90 + ",rubberband=pitch=0.92,asoftclip=type=tanh:threshold=0.7,equalizer=f=2600:t=q:w=1:g=3,aecho=0.9:0.6:34|58:0.1|0.06"),
 # A loudspeaker in a corridor.
 "station": ("en_US-kristin-medium", 0.96, "[0]" + E % 260 + ",lowpass=f=5600,asoftclip=type=tanh:threshold=0.8,equalizer=f=1900:t=q:w=1:g=3,aecho=0.9:0.55:28|61:0.16|0.09"),
 # An older British officer who never raises his voice: thin, crisp, close by, in a large hard room. Of another speech model, Kokoro.
 "empire": ("kokoro:bm_george", 1.14, "[0]" + E % 130 + ",equalizer=f=260:t=q:w=1:g=-3,equalizer=f=3200:t=q:w=1:g=4,aecho=0.9:0.5:31|59:0.08|0.05"),
}

# Slower or faster, how much of its melody (1: as the voice speaks), higher or lower by so many semitones, rising or falling by so many
# from begin to end, louder or softer, and how lively the voice itself is.
MOODS = {
 "dry":     (1.00, 0.55,  0.0,  0.0, 1.00, 0.4),		# "Observation:"
 "plain":   (1.00, 1.15,  0.0,  0.0, 1.00, 0.6),
 "excited": (0.90, 1.75,  2.5,  1.5, 1.15, 0.8),
 "sad":     (1.22, 0.70, -2.0, -2.0, 0.85, 0.5),
 "sly":     (1.10, 1.30, -1.0, -0.5, 0.90, 0.6),
 "cold":    (1.00, 0.72, -1.2, -1.6, 1.00, 0.5),		# The officer: level, and falling at the end of each sentence.
 "shocked": (0.94, 1.80,  2.0, -1.5, 1.15, 0.8),
}

def melody(path, mood):
    """Changes how a recording goes up and down, with Praat."""
    import parselmouth
    from parselmouth.praat import call
    _, wide, higher, drift, loud, _ = MOODS[mood]
    sound = parselmouth.Sound(path)
    work = call(sound, "To Manipulation", 0.01, 60, 350)
    tier = call(work, "Extract pitch tier")
    count = call(tier, "Get number of points")
    if count > 2:
        points = [(call(tier, "Get time from index", i), call(tier, "Get value at index", i)) for i in range(1, count + 1)]
        middle = sorted(f for _, f in points)[count // 2]
        new = call("Create PitchTier", "new", 0, sound.duration)
        for t, f in points:
            up = max(-9, min(9, 12 * math.log2(f / middle) * wide)) + higher + drift * (t / sound.duration - .5)
            call(new, "Add point", t, middle * 2 ** (up / 12))
        call([new, work], "Replace pitch tier")
        sound = call(work, "Get resynthesis (overlap-add)")
    sound.values[:] = (sound.values * loud).clip(-.99, .99)
    sound.save(path, "WAV")

def parts(text):
    """[(mood, words)]: what stands before a colon is said drily."""
    found, mood = [], "plain"
    for piece in re.split(r"(\{\w+\}|(?:(?<=[.!?] )|^)[A-Z][a-z]+(?: [a-z]+)?:)", text):
        if re.fullmatch(r"\{\w+\}", piece):
            mood = piece[1:-1]
        elif piece.endswith(":"):
            found.append(("dry", piece[:-1] + "."))
            mood = "plain"
        elif piece.strip():
            found.append((mood, piece.strip()))
    return found

def kokoro(folder, jobs):
    """Speaks [(voice, slowness, text, file)] with Kokoro, each sentence by itself: he lets every one sink in."""
    import numpy as np, soundfile
    from kokoro_onnx import Kokoro
    model = Kokoro(folder + "/kokoro/model.onnx", folder + "/kokoro/voices.bin")
    for voice, slow, text, path in jobs:
        for i, sentence in enumerate(re.findall(r"[^.?!]+[.?!]+", text)):
            sound, rate = model.create(sentence.strip(), voice=voice, speed=1 / slow, lang="en-gb")
            loud = np.nonzero(np.abs(sound) > 0.01)[0]
            sound = sound[max(0, loud[0] - rate // 50):loud[-1] + rate // 20]
            soundfile.write("%s.%d.wav" % (path, i), np.concatenate([sound, np.zeros(int(rate * 0.27), np.float32)]), rate, subtype="PCM_16")

def make(folder, name, event, text, temp):
    model, slow, effect = CHARACTERS[name]
    said, done, small = (os.path.join(temp, "%s-%s-%d.wav" % (name, event, i)) for i in range(3))
    acts = name == "droid"
    pieces = []
    if model.startswith("kokoro:"):		# Spoken already, by main().
        while os.path.exists("%s.%d.wav" % (said, len(pieces))):
            pieces.append("%s.%d.wav" % (said, len(pieces)))
            subprocess.run([folder + "/venv/bin/python", os.path.abspath(__file__), "--melody", pieces[-1], "cold"], check=True)
        text = ""
    for i, (mood, words) in enumerate(parts(text) if acts else [("plain", text)] if text else []):
        pieces.append("%s.%d.wav" % (said, i))
        lively = MOODS[mood][5] if acts else 0.5
        subprocess.run([folder + "/venv/bin/piper", "-m", "%s/models/%s.onnx" % (folder, model), "-f", pieces[-1], "--length-scale", str(slow * MOODS[mood][0]),
                        "--noise-scale", str(lively), "--noise-w-scale", str(lively + 0.1), "--sentence-silence", "0.18"], input=words.encode(), check=True, capture_output=True)
        if acts:
            subprocess.run([folder + "/venv/bin/python", os.path.abspath(__file__), "--melody", pieces[-1], mood], check=True)
    with wave.open(said, "wb") as out:
        for i, piece in enumerate(pieces):
            with wave.open(piece) as w:
                if not i:
                    out.setparams(w.getparams())
                out.writeframes(w.readframes(w.getnframes()))
    subprocess.run(["ffmpeg", "-v", "error", "-y", "-i", said, "-filter_complex", effect + ",apad=pad_dur=0.25,loudnorm=I=-17:TP=-1.5:LRA=7,aresample=%d" % RATE,
                    "-ac", "1", "-c:a", "pcm_s16le", done], check=True)
    with wave.open(done) as w:
        assert w.getframerate() == RATE and w.getnchannels() == 1
        sound = array.array("h", w.readframes(w.getnframes()))
    end = len(sound)
    while end > 1 and abs(sound[end - 1]) < 60:			# The silence at the end.
        end -= 1
    # A quarter of the size: IMA ADPCM, in blocks of 1024 bytes. The decoder is in announcer.cpp.
    subprocess.run(["ffmpeg", "-v", "error", "-y", "-f", "s16le", "-ar", str(RATE), "-ac", "1", "-i", "-", "-c:a", "adpcm_ima_wav", "-block_size", "1024", small],
                   input=sound[:end].tobytes(), check=True)
    raw = open(small, "rb").read()
    at = raw.index(b"data")
    packed = raw[at + 8:at + 8 + struct.unpack("<I", raw[at + 4:at + 8])[0]]
    return name, event, sound[:end].tobytes(), packed

def main():
    here, folder = os.path.dirname(os.path.abspath(__file__)), os.path.abspath(sys.argv[1])
    with tempfile.TemporaryDirectory() as temp, cf.ThreadPoolExecutor(9) as pool:
        lines = [(name, event + ("~%d" % i if i else ""), text) for name in CHARACTERS for event, said in LINES[name].items() for i, text in enumerate(said)]
        old = {}
        if sys.argv[2:]:
            raw = open(here + "/voices.pak", "rb").read()
            for i in range(struct.unpack_from("<I", raw, 8)[0]):
                entry, at, size = struct.unpack_from("<32sII", raw, 16 + 40 * i)
                old[entry.rstrip(b"\0").decode()] = raw[at:at + size]
        new = [l for l in lines if not sys.argv[2:] or l[0] in sys.argv[2:]]
        spoken = [(CHARACTERS[n][0][7:], CHARACTERS[n][1], text, os.path.join(temp, "%s-%s-0.wav" % (n, event))) for n, event, text in new if CHARACTERS[n][0].startswith("kokoro:")]
        if spoken:
            subprocess.run([folder + "/venv/bin/python", os.path.abspath(__file__), "--kokoro", folder], input=json.dumps(spoken).encode(), check=True)
        jobs = {l: pool.submit(make, folder, *l, temp) for l in new}
        clips = [jobs[l].result() if l in jobs else (l[0], l[1], b"", old[l[0] + "/" + l[1]]) for l in lines]
    # "OSVOICE2", their number, the rate, then of each: "character/event" in 32 bytes (a second line for it: "~1"), where it starts, its length in bytes.
    at, head, body = 16 + 40 * len(clips), b"OSVOICE2" + struct.pack("<II", len(clips), RATE), b""
    for name, event, _, sound in clips:
        head += struct.pack("<32sII", ("%s/%s" % (name, event)).encode(), at + len(body), len(sound))
        body += sound
    with open(here + "/voices.pak", "wb") as f:
        f.write(head + body)
    fresh = sys.argv[2:] or list(CHARACTERS)
    for name in fresh:			# To listen to: each character's lines after another.
        with wave.open("%s/listen-%s.wav" % (here, name), "wb") as w:
            w.setnchannels(1); w.setsampwidth(2); w.setframerate(RATE)
            for n, event, sound, _ in clips:
                if n == name:
                    w.writeframes(sound + bytes(RATE))
    for name in fresh:
        mine = [(e, array.array("h", s)) for n, e, s, _ in clips if n == name]
        print(name, len(mine), "lines, %.1f to %.1f s" % (min(len(s) for _, s in mine) / RATE, max(len(s) for _, s in mine) / RATE),
              "peaks %d to %d" % (min(max(map(abs, s)) for _, s in mine), max(max(map(abs, s)) for _, s in mine)))
if sys.argv[1] == "--melody":
    melody(sys.argv[2], sys.argv[3])
elif sys.argv[1] == "--kokoro":
    kokoro(sys.argv[2], json.load(sys.stdin))
else:
    main()
