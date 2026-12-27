// The built-in instruments as the picker lists them (port of the list in Source/MainTracks.cpp): [label, description, search words]
// per category. The label in lower case is the name in model.INSTRUMENTS, except where `name` says otherwise.
import { INSTRUMENTS } from '../model.mjs';

const LIST = `
Classic|Synth|Subtractive: saw oscillator, low-pass filter|synth subtractive saw filter
Classic|Piano|Electric piano, FM style|piano keys electric ep rhodes tine
Classic|Drum machine=drums|16 synthesized pads, notes C1 and up|drum drums kit beat percussion kick snare
Classic|Organ|Drawbar organ: sustained, no decay|organ drawbar hammond church keys
Bass|Bass|Punchy saw plus sub-octave, low-pass filtered|bass sub low 808 bassline
Bass|Sub bass|Pure low sine, very deep|sub bass sine deep low 808
Bass|Reese bass|Three detuned saws that growl and drift|reese bass dnb drum and bass detuned growl techno dark
Bass|FM bass|Hard, metallic FM bass that mellows out|fm bass growl metallic dx digital techno
Bass|Moog bass|Fat, round saw + square bass with a soft sweep|moog bass analog fat round classic synth
Bass|Wobble bass|Filter wobbling about 2.5 times a second|wobble bass dubstep lfo wub
Bass|Rumble bass|Saturated deep sine: the dark rumble under a kick|rumble bass techno kick sub saturated dark low
Bass|Pluck bass|Round plucked string bass|pluck bass string finger acoustic electric
Acid|Acid bass|Resonant saw with a filter sweep on every note|acid bass 303 resonant squelch sweep tb
Acid|Acid square|Square wave 303 bass with a filter sweep|acid square 303 bass resonant tb sweep
Acid|Acid lead|Higher, squelchy saw lead|acid lead 303 squelch resonant melody
Acid|Squelch|Extreme resonance and a fast filter zap|squelch zap resonant acid scream
Acid|Acid stab|Short, snappy filtered chord stab|acid stab chord short house
Acid|Rave stab|Five detuned saws, short and bright|rave stab supersaw hoover chord
Acid|Acid pluck|Resonant saw pluck with a sweep|acid pluck 303 short sweep
Leads and winds|Lead|Square lead with pulse-width movement|lead square pulse melody solo
Leads and winds|Saw lead|Two detuned saws with vibrato|saw lead supersaw detuned trance solo
Leads and winds|Chip lead|25 % pulse wave, 8-bit game sound|chip chiptune 8-bit game pulse square
Leads and winds|Brass|Saw section whose filter opens after the attack|brass trumpet horn section stab
Leads and winds|Flute|Soft sine with breath noise and vibrato|flute wind breath recorder woodwind
Wood and brass|Clarinet|Hollow, woody reed (odd harmonics)|clarinet wood woodwind reed hollow orchestra
Wood and brass|Oboe|Nasal, penetrating double reed|oboe wood woodwind reed nasal orchestra
Wood and brass|Bassoon|Low, reedy and warm|bassoon wood woodwind reed low orchestra
Wood and brass|Saxophone|Reedy sax with delayed vibrato and a little growl|sax saxophone alto tenor jazz wood brass reed
Wood and brass|Trumpet|Bright brass that blats open on every note|trumpet brass horn bright fanfare
Wood and brass|Trombone|Darker, slower brass|trombone brass slide horn dark
Wood and brass|French horn|Mellow, round brass with a soft attack|french horn brass mellow round orchestra
Wood and brass|Recorder|Pure, simple wooden flute with a little chiff|recorder wood flute woodwind pure simple
Wood and brass|Pan flute|Airy flute with plenty of breath|pan flute panpipes breath airy wood woodwind
Wooden percussion|Xylophone|Bright wooden bars with a quick 'tok'|xylophone wood mallet bars percussion marimba wooden
Wooden percussion|Wood block|Short, hollow wooden knock|wood block woodblock knock percussion click wooden
Wooden percussion|Temple block|Rounder, lower wooden thump|temple block wood thump percussion hollow wooden
Wooden percussion|Log drum|Round slit-drum tone that drops in pitch|log drum slit drum wood tongue amapiano percussion wooden
Wooden percussion|Claves|Two hard sticks: a very short tick|claves sticks wood tick percussion wooden
Pads and strings|Strings|Warm detuned pad with a slow attack|strings pad ensemble warm ambient orchestra
Pads and strings|Warm pad|Slow, dark and wide pad|pad warm ambient soft atmosphere
Cyberpunk|Neon brass|Swelling film-score synth brass|neon brass cyberpunk blade runner synthwave cinematic cs80
Cyberpunk|Sync lead|Tearing hard-sync lead|sync lead cyberpunk neon scream aggressive synthwave
Cyberpunk|Chrome bass|Distorted, moving bass with a clean sub|chrome bass cyberpunk distorted grit industrial synthwave
Cyberpunk|Hologram|Glassy, flickering digital keys|hologram cyberpunk digital glass fm keys bell data
Cyberpunk|Megacity drone|Dark city wall of sound with faint rain|megacity drone cyberpunk city rain dark ambient
Dystopian|Air raid siren|Wailing siren that winds up and down|air raid siren dystopian alarm war warning
Dystopian|Broken radio|Crushed static that cuts out|broken radio dystopian static glitch noise lofi transmission
Dystopian|Doom bell|Huge cracked bell that tolls for a long time|doom bell dystopian toll funeral dark metal
Dystopian|Iron clang|Struck metal from a dead factory|iron clang dystopian metal factory industrial percussion anvil
Dystopian|Reactor hum|Throbbing electrical hum|reactor hum dystopian electric power drone buzz
Synth brass|Analog brass|Classic 80s synth brass|analog brass synth 80s poly jump horn
Synth brass|Brass stab|Short, punchy brass hit|brass stab synth hit short punchy funk
Synth brass|Braam|Huge, snarling trailer horn|braam brass synth trailer cinematic huge dark inception
Synth brass|Soft brass|Mellow brass that swells in|soft brass synth mellow swell warm horn
Synth brass|Laser brass|Resonant brass that swoops onto the note|laser brass synth neon swoop resonant synthwave
Eerie|Theremin|Wavering tone that slides into each note|theremin eerie scifi horror wavering vibrato ghost
Eerie|Ghost choir|Faint voices drifting out of tune|ghost choir eerie voices horror haunted spooky
Eerie|Haunted music box|Sour, sagging music box|haunted music box eerie horror creepy toy detuned
Eerie|Whispers|Breathy murmurs that seem to talk|whispers eerie voices breath horror spooky murmur
Eerie|Glass harmonica|Thin, singing rubbed glass|glass harmonica eerie crystal singing rubbed ethereal
Ambient|Bloom|Soft pad that swells and slowly opens up|bloom pad ambient swell open evolving soft flower
Ambient|Drone|Deep, slowly breathing low drone|drone ambient dark low sustain atmosphere
Ambient|Glass pad|Pure, glassy pad with slow shimmer|glass pad ambient pure crystal atmosphere
Ambient|Choir pad|Soft, airy vocal-like pad|choir pad voice vocal ambient aah
Ambient|Shimmer|Octave and fifth partials that swell and fade|shimmer ambient octave swell evolving
Ambient|Dark pad|Heavy, muffled, very slow pad|dark pad ambient heavy cinematic low
Ambient|Air pad|Breathy pad with filtered noise|air breath wind noise texture ambient
Ambient|Bowed pad|Slow bowed string swell|bowed strings cello swell ambient
Ambient|Crystal|Slow FM bell pad that evolves|crystal bell fm evolving ambient glass
Ambient|Aurora|Glowing partials that drift in and out|aurora ambient shimmer glow evolving northern lights
Ambient|Tape pad|Warm pad with wobbling tape pitch|tape pad lofi wobble warm vintage ambient
Ambient|Cathedral|Huge, slow church organ|cathedral organ church choir pipe ambient
Ambient|Frozen|Icy detuned saws with a slowly moving filter|frozen ice cold pad saw ambient evolving
Ambient|Nebula|Evolving FM cloud with a touch of noise|nebula space cloud fm evolving ambient texture
Ambient|Music box|Tiny, delicate music box|music box lullaby toy bell ambient
Noise|White noise|Steady white noise, tone sets the brightness|white noise hiss static sound effect
Noise|Pink noise|Softer noise with less treble|pink noise rain soft hiss
Noise|Brown noise|Deep rumbling noise|brown noise red rumble low thunder
Noise|Wind|Noise that whistles around the played pitch|wind whistle noise ambient air howl
Noise|Waves|Swelling, rolling ocean noise|waves ocean sea surf noise ambient
Noise|Steam|Short hissing burst|steam hiss burst noise snare riser
Noise|Crackle|Sparse pops like vinyl or fire|crackle vinyl fire pops dust noise
Plucked and mallets|Pluck|Plucked string (Karplus-Strong)|pluck guitar string acoustic karplus
Plucked and mallets|Harp|Bright, long ringing string|harp string pluck ring
Plucked and mallets|Bell|FM bell, rings and fades|bell chime glockenspiel fm
Plucked and mallets|Vibraphone|Soft mallet tone with tremolo|vibraphone vibes mallet tremolo jazz
Plucked and mallets|PA chime|The 'ding-dong' before an announcement|pa chime announcement mall airport station ding dong gong
Plucked and mallets|Marimba|Short, woody mallet|marimba xylophone mallet wood
Plucked and mallets|Kalimba|Plinky thumb piano|kalimba thumb piano mbira pluck`;

// The categories are shown in alphabetical order, ignoring case (the picker puts the favourites above them); within a
// category the order of the list holds.
const byCategory = (a, b) => { const x = a.category.toLowerCase(), y = b.category.toLowerCase(); return x < y ? -1 : x > y ? 1 : 0; };
export const ITEMS = LIST.trim().split('\n').map((line) => {
  const [category, label, detail, words] = line.split('|');
  const [shown, name = shown.toLowerCase()] = label.split('=');
  return { category, label: shown, detail, words, index: INSTRUMENTS.indexOf(name) };
}).sort(byCategory);

// The instruments for which a track keeps an envelope of its own (the one it plays, and those put aside).
export const envMarked = (track) => new Set([...(track?.env.custom ? [track.instrument] : []), ...(track?.envStash ?? []).map((s) => s.instrument)]);

// Every word typed has to appear in the label or the search words.
export function search(query, items = ITEMS) {
  const terms = query.toLowerCase().split(/\s+/).filter(Boolean);
  return items.filter((it) => terms.every((q) => (it.label.toLowerCase() + ' ' + it.words).includes(q)));
}
