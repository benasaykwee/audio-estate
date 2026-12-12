/* PALLBEARER patch library — the factory file, the reader, the user store.
   node tests/pallbearer_library_test.js

   The library is the second door a stranger's values come through (the
   #p= link is the first), so most of this file is hostile input: files
   that are not libraries, libraries from the future, patches with values
   out of range, names with markup in them, a localStorage somebody else
   wrote to, and a storage that refuses to store. Every one of them must
   end in a sanitized patch or a sentence, never a throw and never a value
   the core did not clamp.

   The plugin's half (FactoryPatches.h against the same JSON) is in
   tests/pallbearer_plugin_test.js, and the host-facing half (programs set
   real parameters) in tests/state_roundtrip.cpp. */
'use strict';
var fs = require('fs');
var path = require('path');
var PB = require('../pallbearer_core.js');
var L = require('../pallbearer_library.js');

var ROOT = path.join(__dirname, '..');
var FACTORY_TEXT = fs.readFileSync(path.join(ROOT, 'patches', 'factory.json'), 'utf8');
var HTML = fs.readFileSync(path.join(ROOT, 'pallbearer.html'), 'utf8');

var pass = 0, fail = 0, section = '';
function S(n) { section = n; console.log('\n── ' + n + ' ' + '─'.repeat(Math.max(0, 54 - n.length))); }
function ok(name, cond, detail) {
  if (cond) { pass++; console.log('  ✓ ' + name + (detail ? '   ' + detail : '')); }
  else { fail++; console.log('  ✗ ' + name + (detail ? '   ' + detail : '') + '   [' + section + ']'); }
}
function same(a, b) { return JSON.stringify(a) === JSON.stringify(b); }
function throws(fn) { try { fn(); return false; } catch (e) { return true; } }

/* a storage that behaves like localStorage, and can be made to misbehave */
function FakeStorage() {
  var m = {};
  this.failSet = false; this.failGet = false;
  this.getItem = function (k) { if (this.failGet) throw new Error('SecurityError'); return Object.prototype.hasOwnProperty.call(m, k) ? m[k] : null; };
  this.setItem = function (k, v) {
    if (this.failSet) { var e = new Error('quota'); e.name = 'QuotaExceededError'; throw e; }
    m[k] = String(v);
  };
  this.raw = m;
}

/* Every numeric parameter in range and every enum on its list: the check
   that a patch is something the core could have produced itself. */
function inRange(p) {
  for (var i = 0; i < PB.PARAMS.length; i++) {
    var d = PB.PARAMS[i], v = p[d.id];
    if (d.type === 'enum') { if (d.options.indexOf(v) < 0) return d.id; }
    else if (typeof v !== 'number' || !isFinite(v) || v < d.min || v > d.max) return d.id;
  }
  return Object.keys(p).length === PB.PARAMS.length ? '' : 'key count';
}

// -------------------------------------------------------------------
S('I · the factory file');
// -------------------------------------------------------------------
var fac = L.readLibraryText(FACTORY_TEXT);
var raw = JSON.parse(FACTORY_TEXT);
ok('patches/factory.json reads as a library', fac.ok, fac.error);
ok('it is format ' + L.FORMAT + ' v' + L.VERSION, raw.format === L.FORMAT && raw.version === L.VERSION);
ok('it holds the nine voices the page always had', fac.patches.length === 9,
   fac.patches.map(function (p) { return p.name; }).join(' · '));
ok('every factory patch is CLEAN: sanitize() changes nothing in any of them', fac.notes.length === 0, fac.notes.join('; '));
ok('every factory patch sanitizeReport()s clean, checked one by one',
   raw.patches.every(function (e) { return PB.sanitizeReport(e.patch).clean; }));
ok('every factory name is already clean (the button says what the file says)',
   raw.patches.every(function (e, i) { return L.cleanName(e.name) === e.name && fac.patches[i].name === e.name; }));
ok('no two factory voices are the same sound',
   (function () {
     var seen = {};
     return fac.patches.every(function (p) { var k = JSON.stringify(p.patch); if (seen[k]) return false; seen[k] = 1; return true; });
   })());
ok('no factory voice is just the defaults',
   fac.patches.every(function (p) { return !same(p.patch, PB.defaults()); }));
ok('every factory patch is complete and in range', fac.patches.every(function (p) { return inRange(p.patch) === ''; }));
ok('the opening voice, Precision, is there by name', fac.patches.some(function (p) { return p.name === 'Precision'; }));
ok('Precision keeps the values it had as a literal (spot check: tone 2600, pickups at 0.25)',
   (function () { var p = fac.patches[0].patch; return p.tone === 2600 && p.pickupA === 0.25 && p.pickupB === 0.25 && p.tuning === 'standard-4'; })());

// -------------------------------------------------------------------
S('II · names');
// -------------------------------------------------------------------
ok('a plain name passes untouched', L.cleanName('Thumb on the B') === 'Thumb on the B');
ok('markup cannot get into a name', L.cleanName('<img src=x onerror=alert(1)>') === 'img src=x onerror=alert(1)');
ok('an ampersand is kept (a factory name has one) and escaped where it is shown', L.cleanName('Bridge & bright') === 'Bridge & bright');
ok('control characters, line separators and runs of space fold to one space',
   L.cleanName('a\u0000b\nc\u2028d   e\t') === 'a b c d e');
ok('a name is cut to ' + L.MAX_NAME + ' characters', L.cleanName(new Array(200).join('x')).length === L.MAX_NAME);
ok('a non-string name is no name', L.cleanName(42) === '' && L.cleanName(null) === '' && L.cleanName({}) === '');
ok('whitespace alone is no name', L.cleanName('   \n ') === '');

// -------------------------------------------------------------------
S('III · reading a file somebody hands it');
// -------------------------------------------------------------------
ok('not an object: refused with a reason', !L.readLibrary(null).ok && L.readLibrary(null).error.length > 0);
ok('an array: refused', !L.readLibrary([1, 2]).ok);
ok('another instrument\'s file: refused', !L.readLibrary({ instrument: 'NECROPHONE', patch: {} }).ok);
ok('a library from the future (v2): refused, not half-read',
   (function () { var r = L.readLibrary({ format: L.FORMAT, version: 2, patches: [{ name: 'x', patch: {} }] });
                  return !r.ok && r.patches.length === 0 && /version 2/.test(r.error); })());
ok('a version that is not a number: refused', !L.readLibrary({ format: L.FORMAT, version: 'one', patches: [] }).ok);
ok('a library whose patches are not a list: refused', !L.readLibrary({ format: L.FORMAT, version: 1, patches: {} }).ok);
ok('text that is not JSON: refused, not thrown', !L.readLibraryText('{"format":').ok);
ok('text past ' + (L.MAX_TEXT >> 10) + ' KiB: refused before parsing', !L.readLibraryText(new Array(L.MAX_TEXT + 2).join(' ')).ok);
ok('a non-string: refused, not thrown', !L.readLibraryText(undefined).ok);

var single = L.readLibrary({ instrument: 'PALLBEARER', version: '0.3', patch: PB.sanitize({ tone: 999 }) }, 'my take');
ok('the page\'s own single-patch export ({instrument, version, patch}) imports',
   single.ok && single.patches.length === 1 && single.patches[0].patch.tone === 999);
ok('and it takes the file\'s name when it carries none', single.patches[0].name === 'my take');

var hostile = L.readLibrary({ format: L.FORMAT, version: 1, patches: [
  { name: 'Too loud', patch: { level: 1e9, decay: -5, style: 'banjo', tone: 'bright', mystery: 1 } },
  { name: 'Fine', patch: { tone: 1000 } },
  'not a patch',
  { name: 'No body' },
  { name: '<b>Fine</b>', patch: {} },
  { name: 'Fine', patch: { tone: 2000 } },
  { patch: { tone: 3000 } }
] });
ok('a hostile library still loads what it can', hostile.ok && hostile.patches.length === 5,
   hostile.patches.map(function (p) { return p.name; }).join(' · '));
var loud = hostile.patches[0].patch;
ok('a value out of range is clamped by the core, not trusted', loud.level === 2 && loud.decay === 0.5);
ok('a choice off the list falls back to the default', loud.style === 'finger');
ok('a value that is not a number becomes the default', loud.tone === PB.PARAM_BY_ID.tone.def);
ok('every loaded patch is complete and in range', hostile.patches.every(function (p) { return inRange(p.patch) === ''; }));
ok('and it SAYS what it changed, in the words the #p= link uses',
   hostile.notes.some(function (n) { return /Too loud/.test(n) && /pulled into range/.test(n) && /not a choice here/.test(n) && /mystery/.test(n); }),
   hostile.notes[0]);
ok('an entry that is not a patch is skipped and named', hostile.notes.some(function (n) { return /entry 3 is not a patch/.test(n); }));
ok('an entry with no patch is skipped and named', hostile.notes.some(function (n) { return /No body/.test(n); }));
ok('a name with markup arrives without it', hostile.patches.some(function (p) { return p.name === 'b Fine /b'; }));
ok('a second "Fine" becomes "Fine (2)", never a silent overwrite',
   hostile.patches.filter(function (p) { return p.name === 'Fine (2)' && p.patch.tone === 2000; }).length === 1);
ok('a nameless entry gets a name', hostile.patches.some(function (p) { return p.name === 'Untitled 7'; }));

var proto = L.readLibraryText('{"format":"' + L.FORMAT + '","version":1,"patches":[{"name":"p","patch":{"__proto__":{"polluted":1},"tone":500}}]}');
ok('a __proto__ key in a patch pollutes nothing', proto.ok && ({}).polluted === undefined && proto.patches[0].patch.tone === 500);

var many = { format: L.FORMAT, version: 1, patches: [] };
for (var i = 0; i < L.MAX_PATCHES + 10; i++) many.patches.push({ name: 'p' + i, patch: {} });
var big = L.readLibrary(many);
ok('a library past ' + L.MAX_PATCHES + ' patches is cut there, and says so',
   big.ok && big.patches.length === L.MAX_PATCHES && big.notes.some(function (n) { return /first 256/.test(n); }));

// -------------------------------------------------------------------
S('IV · writing, and reading back what was written');
// -------------------------------------------------------------------
ok('the defaults are an empty delta', same(L.delta(PB.defaults()), {}));
ok('a delta holds only what moved', same(L.delta(PB.sanitize({ tone: 1000, style: 'slap' })), { style: 'slap', tone: 1000 }));
ok('a delta is sanitized first: an out-of-range value is stored clamped', L.delta({ level: 50 }).level === 2);

/* A seeded fuzz of whole patches through write → JSON text → read. */
var s32 = 0x9E3779B9;
function rnd() { s32 ^= s32 << 13; s32 >>>= 0; s32 ^= s32 >>> 17; s32 ^= s32 << 5; s32 >>>= 0; return s32 / 4294967296; }
var fuzzed = [];
for (var f = 0; f < 200; f++) {
  var pf = {};
  PB.PARAMS.forEach(function (d) {
    if (rnd() < 0.5) return;
    pf[d.id] = d.type === 'enum' ? d.options[Math.floor(rnd() * d.options.length)] : d.min + rnd() * (d.max - d.min);
  });
  fuzzed.push({ name: 'fuzz ' + f, patch: PB.sanitize(pf) });
}
var text = JSON.stringify(L.writeLibrary(fuzzed));
var back = L.readLibraryText(text);
ok('200 random patches survive write and read bit-identical', back.ok && back.notes.length === 0 && same(back.patches, fuzzed));
ok('the written file names its format, version and instrument',
   (function () { var o = JSON.parse(text); return o.format === L.FORMAT && o.version === 1 && o.instrument === 'PALLBEARER' && o.coreVersion === PB.VERSION; })());
ok('the factory file survives the same round trip',
   same(L.readLibraryText(JSON.stringify(L.writeLibrary(fac.patches))).patches, fac.patches));

// -------------------------------------------------------------------
S('V · your patches, in localStorage');
// -------------------------------------------------------------------
var factoryNames = fac.patches.map(function (p) { return p.name; });
var st = new FakeStorage();
var U = L.createStore(st, factoryNames);
ok('an empty store lists nothing', U.list().length === 0 && U.notes().length === 0);
var r1 = U.save('Dub', PB.sanitize({ tone: 600, decay: 9 }));
ok('save stores a patch', r1.ok && !r1.replaced && U.list().length === 1 && U.get('Dub').patch.tone === 600);
ok('what is stored is a delta in a library file, not a raw patch',
   (function () { var o = JSON.parse(st.raw[L.STORE_KEY]); return o.format === L.FORMAT && same(o.patches[0].patch, { decay: 9, tone: 600 }); })());
ok('saving under the same name (any case) replaces it, and says so',
   (function () { var r = U.save('dub', PB.sanitize({ tone: 700 })); return r.ok && r.replaced && U.list().length === 1 && U.get('Dub').patch.tone === 700; })());
ok('a factory name cannot be taken (any case)', !U.save('slap', PB.defaults()).ok && /factory/.test(U.save('PRECISION', PB.defaults()).error));
ok('a name that cleans to nothing is refused', !U.save('  <> ', PB.defaults()).ok);
ok('a patch saved out of range is stored clamped', U.save('Hot', { level: 99 }).ok && U.get('Hot').patch.level === 2);
ok('rename moves a patch', U.rename('Hot', 'Warm').ok && !U.get('Hot') && U.get('Warm').patch.level === 2);
ok('rename onto another patch is refused', !U.rename('Warm', 'DUB').ok && U.get('Warm') && U.get('Dub'));
ok('rename onto a factory name is refused', !U.rename('Warm', 'Fretless').ok);
ok('rename of a patch that is not there is refused', !U.rename('Nope', 'Yes').ok);
ok('rename to its own name in another case is allowed', U.rename('Warm', 'WARM').ok && U.get('warm').name === 'WARM');
ok('delete removes exactly one', U.remove('WARM').ok && U.list().length === 1 && U.get('Dub'));
ok('delete of a patch that is not there is refused', !U.remove('WARM').ok);
var mg = U.merge(L.readLibrary({ format: L.FORMAT, version: 1, patches: [{ name: 'Dub', patch: { tone: 300 } }, { name: 'New', patch: {} }] }).patches);
ok('an import never overwrites: a clash is renamed', mg.ok && same(mg.added, ['Dub (2)', 'New']) && U.get('Dub').patch.tone === 700 && U.get('Dub (2)').patch.tone === 300);
ok('an import cannot take a factory name either',
   (function () { var m = U.merge([{ name: 'Slap', patch: PB.defaults() }]); return m.ok && m.added[0] === 'Slap (2)'; })());
ok('export writes the same library the store holds', same(L.readLibrary(U.exportLibrary()).patches, U.list()));

var t2 = new FakeStorage();
t2.setItem(L.STORE_KEY, '{"format":"' + L.FORMAT + '","version":1,"patches":[{"name":"Evil<script>","patch":{"level":"NaN","tone":1e12}}]}');
var U2 = L.createStore(t2, factoryNames);
ok('a tampered store is read through the sanitizer',
   U2.list().length === 1 && U2.list()[0].patch.tone === 12000 && U2.list()[0].patch.level === 0.9 && U2.list()[0].name === 'Evil script');
ok('and it says what it changed', U2.notes().length === 1 && /pulled into range/.test(U2.notes()[0]));
t2.setItem(L.STORE_KEY, 'garbage{');
ok('a store that is not JSON lists nothing and says so, without throwing',
   !throws(function () { U2.list(); }) && U2.list().length === 0 && /could not be read/.test(U2.notes()[0]));
t2.failGet = true;
ok('a storage that refuses to be read lists nothing, without throwing', !throws(function () { U2.list(); }) && U2.list().length === 0);

var t3 = new FakeStorage(), U3 = L.createStore(t3, factoryNames);
U3.save('Keep', PB.defaults());
var before = t3.raw[L.STORE_KEY];
t3.failSet = true;
var full = U3.save('Lost', PB.defaults());
ok('a full storage refuses with a reason, and nothing is half-written',
   !full.ok && /QuotaExceededError/.test(full.error) && t3.raw[L.STORE_KEY] === before);
ok('rename, delete and import refuse the same way', !U3.rename('Keep', 'K2').ok && !U3.remove('Keep').ok && !U3.merge([{ name: 'x', patch: {} }]).ok && t3.raw[L.STORE_KEY] === before);
var U4 = L.createStore(null, factoryNames);
ok('no storage at all (private mode): lists nothing, refuses to save, never throws',
   !throws(function () { U4.list(); U4.save('x', {}); }) && U4.list().length === 0 && !U4.save('x', {}).ok);

// -------------------------------------------------------------------
S('VI · the page reads the library, not a literal');
// -------------------------------------------------------------------
function embed(id) {
  var m = HTML.match(new RegExp('<script type="text/plain" id="' + id + '">([\\s\\S]*?)<' + '/script>'));
  return m ? m[1] : null;
}
ok('the page carries the factory file, byte for byte', embed('factory-src') === FACTORY_TEXT);
ok('the page carries the library code, byte for byte',
   embed('library-src') === fs.readFileSync(path.join(ROOT, 'pallbearer_library.js'), 'utf8'));
ok('the library is evaluated after the core it calls',
   HTML.indexOf('id="core-src"') < HTML.indexOf('id="library-src"') &&
   /\(0, eval\)\(coreSrc\);\s*\(0, eval\)\(document\.getElementById\('library-src'\)/.test(HTML));
ok('the PRESETS literal is gone from the page', !/var PRESETS\s*=/.test(HTML));
ok('the page reads its factory voices through readLibraryText', /PBLib\.readLibraryText\(document\.getElementById\('factory-src'\)/.test(HTML));
ok('the #p= reader still reports through sanitizeReport', /describeReport\(PBm\.sanitizeReport\(o\.p\)\)/.test(HTML));
ok('an import goes through readLibraryText, never straight to the core', /PBLib\.readLibraryText\(text, base\)/.test(HTML));
ok('a patch name reaches the page as textContent or escaped, never raw markup',
   /o\.textContent = p\.name/.test(HTML) && /b\.textContent = p\.name/.test(HTML) &&
   !/say\([^)]*\+ (name|r\.name|p\.name|from) \+/.test(HTML));
/* Evaluate the embedded library the way the page does: indirect eval,
   after the core, in a scope with no require. This is the worklet-scope
   trap from the README, asked of the new file: does it find the core when
   it is only a global? */
ok('the embedded library works when the core is only a global (the page\'s scope)',
   (function () {
     var vm = require('vm');
     var nm = fs.readFileSync(path.join(ROOT, '..', 'shared', 'necromath.js'), 'utf8');
     var sb = { console: console };
     vm.createContext(sb);
     vm.runInContext(nm + '\n' + embed('core-src') + '\n' + embed('library-src') + '\nthis.PB = PB; this.PBLib = PBLib;', sb);
     var r = sb.PBLib.readLibraryText(embed('factory-src'));
     return r.ok && r.patches.length === 9 && same(JSON.parse(JSON.stringify(r.patches)), fac.patches);
   })());

// -------------------------------------------------------------------
console.log('\n' + '═'.repeat(60));
console.log('  patch library — ' + pass + ' passed, ' + fail + ' failed');
console.log('═'.repeat(60) + '\n');
process.exit(fail ? 1 : 0);
