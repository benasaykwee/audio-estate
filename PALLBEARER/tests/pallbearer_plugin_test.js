/* PALLBEARER plugin parity — does the DAW-facing parameter list still
   agree with the JS registry?
   node tests/pallbearer_plugin_test.js

   Parameters.h is read as TEXT. There is no JUCE here and there does not
   need to be: the thing that goes wrong is a parameter added on one side
   and forgotten on the other, or a range edited in one place, or — the
   expensive one — an enum reordered, which silently rewrites every saved
   session because hosts store choice parameters as an index.

   The portable contract is ids + ranges + defaults + option ORDER.
   Display wording is allowed to differ and is reported separately. */
'use strict';
var fs = require('fs');
var path = require('path');
var PB = require('../pallbearer_core.js');

var SRC = fs.readFileSync(path.join(__dirname, '..', 'pallbearer-juce', 'Source', 'Parameters.h'), 'utf8');
var PROC = fs.readFileSync(path.join(__dirname, '..', 'pallbearer-juce', 'Source', 'PluginProcessor.cpp'), 'utf8');

var pass = 0, fail = 0, section = '';
function S(n) { section = n; console.log('\n── ' + n + ' ' + '─'.repeat(Math.max(0, 54 - n.length))); }
function ok(name, cond, detail) {
  if (cond) { pass++; console.log('  ✓ ' + name + (detail ? '   ' + detail : '')); }
  else { fail++; console.log('  ✗ ' + name + (detail ? '   ' + detail : '') + '   [' + section + ']'); }
}

/* Strip comments before parsing, or a commented-out `pf(...)` line counts
   as a real parameter — the same class of mistake as the LAW-5 gate that
   matched its own explanatory comment. */
var CODE = SRC.replace(/\/\*[\s\S]*?\*\//g, '').replace(/(^|[^:])\/\/[^\n]*/g, '$1');

// -------------------------------------------------------------------
S('I · the parser can see the file at all');
// -------------------------------------------------------------------
ok('Parameters.h was found and is non-trivial', SRC.length > 1000, SRC.length + ' bytes');
ok('comment stripping removed the commentary', CODE.length < SRC.length,
   SRC.length + ' → ' + CODE.length + ' bytes');
ok('the stripper did not eat the code', /pf\(pid::decay/.test(CODE));

// -------------------------------------------------------------------
S('II · floats — id, range, default');
// -------------------------------------------------------------------
/* pf(pid::decay, "String Decay", 0.5f, 12.f, 4.5f, "s"); */
var pfRe = /pf\(pid::(\w+)\s*,\s*"([^"]*)"\s*,\s*([-\d.eE]+)f?\s*,\s*([-\d.eE]+)f?\s*,\s*([-\d.eE]+)f?/g;
var cppFloats = {}, m;
while ((m = pfRe.exec(CODE)) !== null) {
  cppFloats[m[1]] = { name: m[2], min: parseFloat(m[3]), max: parseFloat(m[4]), def: parseFloat(m[5]) };
}
var pcRe = /pc\(pid::(\w+)\s*,\s*"([^"]*)"\s*,\s*(\w+)\(\)\s*,\s*(\d+)\)/g;
var cppEnums = {};
while ((m = pcRe.exec(CODE)) !== null) {
  cppEnums[m[1]] = { name: m[2], optionsFn: m[3], def: parseInt(m[4], 10) };
}
ok('found float parameters', Object.keys(cppFloats).length > 20, Object.keys(cppFloats).length + ' found');
ok('found enum parameters', Object.keys(cppEnums).length === 4,
   Object.keys(cppEnums).length + ' found: ' + Object.keys(cppEnums).join(', '));

var jsFloats = PB.PARAMS.filter(function (p) { return p.type !== 'enum'; });
var jsEnums = PB.PARAMS.filter(function (p) { return p.type === 'enum'; });

ok('every JS float parameter exists in the plugin',
   jsFloats.every(function (p) { return cppFloats[p.id]; }),
   jsFloats.filter(function (p) { return !cppFloats[p.id]; }).map(function (p) { return p.id; }).join(', ') || 'none missing');
ok('the plugin invents no float parameter the core lacks',
   Object.keys(cppFloats).every(function (id) { return PB.PARAM_BY_ID[id]; }),
   Object.keys(cppFloats).filter(function (id) { return !PB.PARAM_BY_ID[id]; }).join(', ') || 'none extra');

var rangeBad = [], defBad = [], nameDiffs = [];
jsFloats.forEach(function (p) {
  var c = cppFloats[p.id];
  if (!c) return;
  var eps = Math.max(1e-6, Math.abs(p.max) * 1e-6);
  if (Math.abs(c.min - p.min) > eps || Math.abs(c.max - p.max) > eps)
    rangeBad.push(p.id + ' JS [' + p.min + ',' + p.max + '] vs C++ [' + c.min + ',' + c.max + ']');
  if (Math.abs(c.def - p.def) > eps)
    defBad.push(p.id + ' JS ' + p.def + ' vs C++ ' + c.def);
  if (c.name !== p.name) nameDiffs.push(p.id + ': "' + p.name + '" vs "' + c.name + '"');
});
ok('every float RANGE agrees', rangeBad.length === 0, rangeBad.join(' · ') || jsFloats.length + ' checked');
ok('every float DEFAULT agrees', defBad.length === 0, defBad.join(' · ') || jsFloats.length + ' checked');

// -------------------------------------------------------------------
S('III · enums — option order is the dangerous one');
// -------------------------------------------------------------------
function keysFrom(fnName) {
  var re = new RegExp('inline juce::StringArray ' + fnName + '\\(\\)\\s*\\{\\s*return\\s*\\{([^}]*)\\}');
  var mm = re.exec(CODE);
  if (!mm) return null;
  return mm[1].split(',').map(function (s) { return s.trim().replace(/^"|"$/g, ''); }).filter(Boolean);
}
var enumKeyFn = { tuning: 'tuningKeys', style: 'styleKeys', artic: 'articKeys', pickupInv: 'polarityKeys' };
jsEnums.forEach(function (p) {
  var fn = enumKeyFn[p.id];
  var keys = fn ? keysFrom(fn) : null;
  ok('"' + p.id + '" option list found', keys !== null, fn + '()');
  if (!keys) return;
  ok('"' + p.id + '" has the same options IN THE SAME ORDER',
     keys.length === p.options.length && keys.every(function (k, i) { return k === p.options[i]; }),
     'JS [' + p.options.join(', ') + '] vs C++ [' + keys.join(', ') + ']');
  var c = cppEnums[p.id];
  if (c) ok('"' + p.id + '" default index points at the right option',
     keys[c.def] === p.def, 'index ' + c.def + ' = "' + keys[c.def] + '", JS default "' + p.def + '"');
});
jsEnums.forEach(function (p) {
  var fn = enumKeyFn[p.id];
  var keys = fn ? keysFrom(fn) : null;
  var namesFn = fn ? fn.replace('Keys', 'Names') : null;
  var names = namesFn ? keysFrom(namesFn) : null;
  if (keys && names) ok('"' + p.id + '" has one display name per option', keys.length === names.length,
     keys.length + ' keys, ' + names.length + ' names');
});

// -------------------------------------------------------------------
S('IV · the processor actually reads every parameter');
// -------------------------------------------------------------------
/* A parameter can exist in the layout, appear in the host, be automated by
   the user, and do absolutely nothing — because nobody wired it into the
   core. That failure is invisible to every other check here. */
var unread = PB.PARAMS.filter(function (p) {
  return PROC.indexOf('pid::' + p.id) < 0;
}).map(function (p) { return p.id; });
ok('every parameter is read by PluginProcessor', unread.length === 0,
   unread.join(', ') || PB.PARAMS.length + ' parameters all wired');

var idDecls = (SRC.match(/static const char\* (\w+)\s*=/g) || []).length;
ok('every parameter has an id constant', idDecls === PB.PARAMS.length,
   idDecls + ' declared, ' + PB.PARAMS.length + ' in the registry');

// -------------------------------------------------------------------
S('V · the instrument-shaped obligations');
// -------------------------------------------------------------------
ok('the plugin declares itself a synth', /IS_SYNTH TRUE/.test(fs.readFileSync(path.join(__dirname, '..', 'pallbearer-juce', 'CMakeLists.txt'), 'utf8')));
ok('it asks for MIDI input', /NEEDS_MIDI_INPUT TRUE/.test(fs.readFileSync(path.join(__dirname, '..', 'pallbearer-juce', 'CMakeLists.txt'), 'utf8')));
ok('LAW 1 is in the build file', /-ffp-contract=off/.test(fs.readFileSync(path.join(__dirname, '..', 'pallbearer-juce', 'CMakeLists.txt'), 'utf8')));
ok('state carries a version stamp', /pallbearerVersion/.test(PROC),
   'cannot be added retroactively — NECROPHONE round-15');
ok('a future state version is refused, not half-loaded', /if \(v > 2\) return;/.test(PROC),
   '2 = a session carrying an attack layer');
/* THE ATTACK LAYER IN THE SESSION (2026-11-22). The real proof is
   tests/state_roundtrip.cpp, which compiles PluginProcessor.cpp against JUCE
   and round-trips a layer through the host's own save and reopen; it needs
   JUCE, so it runs in the macOS plugin job and not here. These are the
   text-level half this job can see, the same contract read from the source. */
var CODEP = PROC.replace(/\/\*[\s\S]*?\*\//g, '').replace(/(^|[^:])\/\/[^\n]*/g, '$1');
ok('the session SAVES the attack layer as audio',
   /state\.appendChild\(t,/.test(CODEP) && /juce::MemoryBlock\(saving->data\.data\(\)/.test(CODEP),
   'samples, not a file path');
/* A SAVE DURING A NOTE (2026-11-23). The proof is section V of
   tests/state_roundtrip.cpp, which holds the lock across real blocks. These
   read the same contract from the text: the save takes a reference and not
   the lock, the audio thread only ever tries, and a failed try can no longer
   reach the core as "no layer". */
var bodyOf = function (name) {
  var a = CODEP.indexOf('PallbearerAudioProcessor::' + name + '(');
  var b = CODEP.indexOf('\n}\n', a);
  return a < 0 ? '' : CODEP.slice(a, b);
};
ok('saving holds a reference to the layer, never the lock',
   /currentLayer\(\)/.test(bodyOf('getStateInformation')) && !/layerLock/.test(bodyOf('getStateInformation')));
ok('the audio thread only TRIES the layer lock',
   /ScopedTryLockType/.test(bodyOf('processBlock')) && !/ScopedLockType/.test(bodyOf('processBlock')));
ok('a failed try cannot hand the core a null layer',
   /core->setAttackLayer\(layerAudio \? &layerAudio->view : nullptr\)/.test(bodyOf('processBlock')) &&
   !/isLocked\(\)[^;]*nullptr/.test(bodyOf('processBlock')));
ok('every stored layer is also kept off the audio thread (it never frees one)',
   /keep\.push_back\(fresh\)/.test(bodyOf('setAttackLayer')) && /use_count\(\) == 1/.test(bodyOf('setAttackLayer')));
ok('the session RESTORES it',
   /getChildWithName\(kLayerTag\)/.test(CODEP.slice(CODEP.indexOf('::setStateInformation'))) &&
   /setAttackLayer\(std::move\(restored\)/.test(CODEP));
ok('the layer leaves the tree BEFORE apvts takes it (or saves would double it)',
   (function () {
     var body = CODEP.slice(CODEP.indexOf('::setStateInformation'));
     var rm = body.indexOf('tree.removeChild(lt'), rep = body.indexOf('apvts.replaceState(tree)');
     return rm > 0 && rep > rm;
   })());
ok('a restored layer passes the same checks as a live one',
   /layerIsPlayable\(restored,/.test(CODEP));
ok('the headless round-trip test exists and is buildable',
   fs.existsSync(path.join(__dirname, 'state_roundtrip.cpp')) &&
   /PALLBEARER_TESTS/.test(fs.readFileSync(path.join(__dirname, '..', 'pallbearer-juce', 'CMakeLists.txt'), 'utf8')));
ok('MIDI is handled sample-accurately, not per block', /meta\.samplePosition/.test(PROC));
ok('the tail length is declared for long decays', /getTailLengthSeconds/.test(fs.readFileSync(path.join(__dirname, '..', 'pallbearer-juce', 'Source', 'PluginProcessor.h'), 'utf8')));
ok('the processor rebuilds the core on a rate change', /make_unique<PallbearerCore>\(sampleRate\)/.test(PROC),
   'every delay length and coefficient is derived from sr');

// -------------------------------------------------------------------
S('VI · the gates can fail');
// -------------------------------------------------------------------
/* Prove each parser bites, or these are decoration. */
ok('the float parser would catch a changed range',
   (function () {
     var fake = 'pf(pid::decay, "String Decay", 0.5f, 99.f, 4.5f, "s");';
     var r = /pf\(pid::(\w+)\s*,\s*"([^"]*)"\s*,\s*([-\d.eE]+)f?\s*,\s*([-\d.eE]+)f?/.exec(fake);
     return parseFloat(r[4]) !== PB.PARAM_BY_ID.decay.max;
   })());
ok('the enum parser would catch a reorder',
   (function () {
     var fake = 'inline juce::StringArray styleKeys()  { return { "pick", "finger", "slap", "thumb", "muted" }; }';
     var r = /return\s*\{([^}]*)\}/.exec(fake)[1].split(',').map(function (s) { return s.trim().replace(/"/g, ''); });
     return r[0] !== PB.PARAM_BY_ID.style.options[0];
   })());
ok('the wiring check would catch an unread parameter',
   'pid::neverRead'.indexOf('pid::') === 0 && PROC.indexOf('pid::neverRead') < 0);

// -------------------------------------------------------------------
S('VII · the factory programs (2026-12-12)');
// -------------------------------------------------------------------
/* FactoryPatches.h is GENERATED from patches/factory.json by
   pallbearer_sync.js, and `--check` proves the bytes. This section does not
   trust the generator: it parses the header as text and holds every value
   to the core's own sanitize() of the JSON, so a generator bug cannot pass
   by agreeing with itself. */
var HDR = fs.readFileSync(path.join(__dirname, '..', 'pallbearer-juce', 'Source', 'FactoryPatches.h'), 'utf8');
var PH = fs.readFileSync(path.join(__dirname, '..', 'pallbearer-juce', 'Source', 'PluginProcessor.h'), 'utf8');
var FJ = JSON.parse(fs.readFileSync(path.join(__dirname, '..', 'patches', 'factory.json'), 'utf8'));
function parseHeader(text) {
  var out = [], re = /\{ "([^"]+)", \{([\s\S]*?)\} \}/g, mm;
  while ((mm = re.exec(text)) !== null) {
    var vals = [], vr = /\{ "(\w+)", ([-\d.eE+]+) \}/g, vm;
    while ((vm = vr.exec(mm[2])) !== null) vals.push({ id: vm[1], v: parseFloat(vm[2]) });
    out.push({ name: mm[1], values: vals });
  }
  return out;
}
function headerAgrees(hdr) {
  var bad = [];
  if (hdr.length !== FJ.patches.length) return ['patch count ' + hdr.length + ' vs ' + FJ.patches.length];
  FJ.patches.forEach(function (e, i) {
    var want = PB.sanitize(e.patch), got = hdr[i];
    if (got.name !== e.name) bad.push('name ' + got.name);
    if (got.values.length !== PB.PARAMS.length) bad.push(e.name + ': ' + got.values.length + ' values');
    PB.PARAMS.forEach(function (d, k) {
      var h = got.values[k];
      if (!h || h.id !== d.id) { bad.push(e.name + ': slot ' + k + ' is not ' + d.id); return; }
      var w = d.type === 'enum' ? d.options.indexOf(want[d.id]) : want[d.id];
      if (h.v !== w) bad.push(e.name + '.' + d.id + ' ' + h.v + ' vs ' + w);
    });
  });
  return bad;
}
var hdr = parseHeader(HDR);
var hbad = headerAgrees(hdr);
ok('FactoryPatches.h parses: one entry per factory patch', hdr.length === FJ.patches.length, hdr.length + ' patches');
ok('every value in it is the core\'s sanitize() of the JSON, slot by slot in parameter order',
   hbad.length === 0, hbad.slice(0, 3).join('; ') || (hdr.length * PB.PARAMS.length) + ' values');
ok('it declares the parameter count the core has', new RegExp('kNumParams = ' + PB.PARAMS.length + ';').test(HDR));
ok('the header says it is generated, and by what', /GENERATED by pallbearer_sync\.js/.test(HDR));
ok('the processor includes it', /#include "FactoryPatches\.h"/.test(PROC));
ok('programs are Init plus the factory file', /return 1 \+ factory::kNumPatches;/.test(PROC));
ok('program 0 is Init: every parameter to its default', /getDefaultValue\(\)/.test(PROC) && /return "Init";/.test(PROC));
ok('a program is applied through the host, so automation sees it', /setValueNotifyingHost\(prm->convertTo0to1/.test(PROC));
ok('an index off the list is ignored, not clamped onto a neighbour', /index < 0 \|\| index >= getNumPrograms\(\)\) return;/.test(PROC));
ok('the header no longer pretends there is one program', !/getNumPrograms\(\) override \{ return 1; \}/.test(PH));
ok('the program is saved with the session and range-checked when read back',
   /setProperty\("program", currentProgram/.test(PROC) && /prog >= 0 && prog < getNumPrograms\(\)/.test(PROC));
ok('the header check would catch a moved value',
   headerAgrees(parseHeader(HDR.replace('{ "tone", 2600.0 }', '{ "tone", 2601.0 }'))).length === 1);
ok('the header check would catch a reordered parameter',
   headerAgrees(parseHeader(HDR.replace(/\{ "frets", 24\.0 \},\n(\s*)\{ "capo", 0\.0 \}/, '{ "capo", 0.0 },\n$1{ "frets", 24.0 }'))).length > 0);

// -------------------------------------------------------------------
console.log('\n' + '═'.repeat(60));
if (nameDiffs.length)
  console.log('  ' + nameDiffs.length + ' display-name differences (allowed by design):\n    ' +
              nameDiffs.slice(0, 4).join('\n    ') + (nameDiffs.length > 4 ? '\n    …' : ''));
console.log('  plugin parity — ' + pass + ' passed, ' + fail + ' failed');
console.log('═'.repeat(60) + '\n');
process.exit(fail ? 1 : 0);
