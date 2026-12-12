/* ===================================================================
   PALLBEARER — the sync
   node pallbearer_sync.js          embed NM + core + the patch library into
                                    the HTML, and write FactoryPatches.h
   node pallbearer_sync.js --check  verify every copy matches, exit 1 if not

   The core file is the single source of truth. The HTML carries a verbatim
   copy so the page is one self-contained artifact. This script is the only
   thing allowed to write that copy, and --check is what CI runs.

   LAW 4 — the embed order is load-bearing: nm-src precedes core-src,
   because the core closes over NM. Asserted by byte position, not by hope.

   THE PATCH LIBRARY (2026-12-12). patches/factory.json is the one place the
   factory voices live. This script writes its two copies: the JSON into the
   HTML's factory-src block (with pallbearer_library.js into library-src),
   and pallbearer-juce/Source/FactoryPatches.h for the plugin, whose values
   are the core's own sanitize() of each patch, so the host's programs and
   the browser's buttons cannot disagree. A factory patch that sanitize()
   would have to change is refused here: a factory voice is not allowed to
   lean on the clamp. --check covers all of it, and CI runs --check.
   =================================================================== */

var fs = require('fs');
var path = require('path');

var HERE = __dirname;
var HTML = path.join(HERE, 'pallbearer.html');
var CORE = path.join(HERE, 'pallbearer_core.js');
var NM = path.join(HERE, '..', 'shared', 'necromath.js');
var LIB = path.join(HERE, 'pallbearer_library.js');
var FACTORY = path.join(HERE, 'patches', 'factory.json');
var HEADER = path.join(HERE, 'pallbearer-juce', 'Source', 'FactoryPatches.h');

var check = process.argv.indexOf('--check') >= 0;

function fail(msg) { console.error('✗ ' + msg); process.exit(1); }
function block(id) {
  return new RegExp('(<script type="text/plain" id="' + id + '">)([\\s\\S]*?)(<' + '/script>)');
}

var html = fs.readFileSync(HTML, 'utf8');
var core = fs.readFileSync(CORE, 'utf8');
var nm = fs.readFileSync(NM, 'utf8');
var lib = fs.readFileSync(LIB, 'utf8');
var factory = fs.readFileSync(FACTORY, 'utf8');

/* LAW 3 is checked here rather than trusted, because a literal closing
   script tag in either source silently severs the embed and the page then
   fails in a way that looks like a DSP bug. */
var CLOSER = '<' + '/script>';
if (core.indexOf(CLOSER) >= 0) fail('LAW 3 — pallbearer_core.js contains a literal closing script tag');
if (nm.indexOf(CLOSER) >= 0) fail('LAW 3 — shared/necromath.js contains a literal closing script tag');
if (lib.indexOf(CLOSER) >= 0) fail('LAW 3 — pallbearer_library.js contains a literal closing script tag');
/* The factory file is data, and data is where a stray '</' most easily
   arrives (a patch name). Refused outright rather than escaped, so the
   embed stays byte-identical to the file. */
if (/<\//.test(factory)) fail('LAW 3 — patches/factory.json contains "</", which would sever the embed');

var header = factoryHeader(factory);

var mNm = html.match(block('nm-src'));
var mCore = html.match(block('core-src'));
var mLib = html.match(block('library-src'));
var mFac = html.match(block('factory-src'));
if (!mNm) fail('the HTML has no nm-src block');
if (!mCore) fail('the HTML has no core-src block');
if (!mLib) fail('the HTML has no library-src block');
if (!mFac) fail('the HTML has no factory-src block');

// LAW 4 — order, by byte position
if (html.indexOf('id="nm-src"') > html.indexOf('id="core-src"'))
  fail('LAW 4 — nm-src must appear before core-src in the HTML');
// the library calls the core's sanitize(), so it is evaluated after it
if (html.indexOf('id="core-src"') > html.indexOf('id="library-src"'))
  fail('core-src must appear before library-src in the HTML');

if (check) {
  var okNm = mNm[2] === nm;
  var okCore = mCore[2] === core;
  var okLib = mLib[2] === lib;
  var okFac = mFac[2] === factory;
  var okHdr = fs.existsSync(HEADER) && fs.readFileSync(HEADER, 'utf8') === header;
  if (okNm && okCore && okLib && okFac && okHdr) {
    console.log('✓ embed is byte-identical to source  (NM ' + nm.length + 'b, core ' + core.length + 'b, library ' +
                lib.length + 'b, factory ' + factory.length + 'b)');
    console.log('✓ FactoryPatches.h is what patches/factory.json generates');
    process.exit(0);
  }
  if (!okNm) console.error('✗ nm-src differs from shared/necromath.js  (' + mNm[2].length + 'b embedded vs ' + nm.length + 'b on disk)');
  if (!okCore) console.error('✗ core-src differs from pallbearer_core.js  (' + mCore[2].length + 'b embedded vs ' + core.length + 'b on disk)');
  if (!okLib) console.error('✗ library-src differs from pallbearer_library.js  (' + mLib[2].length + 'b embedded vs ' + lib.length + 'b on disk)');
  if (!okFac) console.error('✗ factory-src differs from patches/factory.json  (' + mFac[2].length + 'b embedded vs ' + factory.length + 'b on disk)');
  if (!okHdr) console.error('✗ pallbearer-juce/Source/FactoryPatches.h is not what patches/factory.json generates');
  console.error('  run: node pallbearer_sync.js');
  process.exit(1);
}

var out = html.replace(block('nm-src'), function (_, a, _b, c) { return a + nm + c; })
              .replace(block('core-src'), function (_, a, _b, c) { return a + core + c; })
              .replace(block('library-src'), function (_, a, _b, c) { return a + lib + c; })
              .replace(block('factory-src'), function (_, a, _b, c) { return a + factory + c; });
fs.writeFileSync(HTML, out);
fs.writeFileSync(HEADER, header);

// re-read and prove it, rather than announcing success on faith
var after = fs.readFileSync(HTML, 'utf8');
var vNm = after.match(block('nm-src'))[2] === nm;
var vCore = after.match(block('core-src'))[2] === core;
var vLib = after.match(block('library-src'))[2] === lib;
var vFac = after.match(block('factory-src'))[2] === factory;
var vHdr = fs.readFileSync(HEADER, 'utf8') === header;
if (!vNm || !vCore || !vLib || !vFac || !vHdr) fail('wrote the embed but it did not verify — refusing to claim success');

console.log('✓ embedded NM (' + nm.length + 'b), core (' + core.length + 'b), library (' + lib.length +
            'b) and factory (' + factory.length + 'b) into pallbearer.html');
console.log('✓ wrote pallbearer-juce/Source/FactoryPatches.h');
console.log('✓ verified byte-identical after write');

/* -------------------------------------------------------------------
   FactoryPatches.h, from the factory JSON, through the real core.
   A function declaration, so it is hoisted above its first use.
   ------------------------------------------------------------------- */
function factoryHeader(text) {
  var PB = require('./pallbearer_core.js');
  var PBLib = require('./pallbearer_library.js');
  var got = PBLib.readLibraryText(text);
  if (!got.ok) fail('patches/factory.json: ' + got.error);
  if (got.notes.length) fail('patches/factory.json is not clean: ' + got.notes.join('; '));
  if (!got.patches.length) fail('patches/factory.json has no patches');
  var raw = JSON.parse(text).patches;
  got.patches.forEach(function (p, i) {
    /* the name as written must be the name as read: cleanName() changing
       a factory name would mean the browser and the host show different
       words for the same voice */
    if (p.name !== raw[i].name) fail('factory patch ' + (i + 1) + ' name "' + raw[i].name + '" is not clean');
    if (!/^[ -~]+$/.test(p.name)) fail('factory patch name "' + p.name + '" must be printable ASCII (it becomes a C++ literal)');
    if (/["\\]/.test(p.name)) fail('factory patch name "' + p.name + '" may not contain a quote or a backslash');
  });
  function num(v) {
    if (typeof v !== 'number' || !isFinite(v)) fail('a non-finite value reached the header');
    var s = String(v);                       // shortest round-trip form, a valid C++ literal
    return /[.eE]/.test(s) ? s : s + '.0';
  }
  var lines = [];
  lines.push('/* PALLBEARER: the factory patches, for the plugin.');
  lines.push('   GENERATED by pallbearer_sync.js from patches/factory.json. DO NOT EDIT:');
  lines.push('   edit the JSON and run `node pallbearer_sync.js`. CI runs --check, which');
  lines.push('   fails if this file is not exactly what the JSON generates.');
  lines.push('');
  lines.push('   Each value is the JS core\'s sanitize() of the patch, so it is in range');
  lines.push('   and complete: every parameter is listed, defaults included. A choice');
  lines.push('   parameter is given as its option INDEX, the way the host stores it. */');
  lines.push('#pragma once');
  lines.push('');
  lines.push('namespace pallbearer {');
  lines.push('namespace factory {');
  lines.push('');
  lines.push('struct Value { const char* id; double value; };');
  lines.push('struct Patch { const char* name; Value values[' + PB.PARAMS.length + ']; };');
  lines.push('');
  lines.push('static constexpr int kNumParams = ' + PB.PARAMS.length + ';');
  lines.push('static constexpr int kNumPatches = ' + got.patches.length + ';');
  lines.push('');
  lines.push('static const Patch kPatches[kNumPatches] = {');
  got.patches.forEach(function (p, pi) {
    lines.push('    { "' + p.name + '", {');
    PB.PARAMS.forEach(function (prm, i) {
      var v = p.patch[prm.id];
      var val = prm.type === 'enum' ? num(prm.options.indexOf(v)) : num(v);
      if (prm.type === 'enum' && prm.options.indexOf(v) < 0) fail('enum value off the list reached the header');
      lines.push('        { "' + prm.id + '", ' + val + ' }' + (i < PB.PARAMS.length - 1 ? ',' : '') +
                 (prm.type === 'enum' ? '   // ' + v : ''));
    });
    lines.push('    } }' + (pi < got.patches.length - 1 ? ',' : ''));
  });
  lines.push('};');
  lines.push('');
  lines.push('} // namespace factory');
  lines.push('} // namespace pallbearer');
  return lines.join('\n') + '\n';
}
