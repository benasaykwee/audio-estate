/* ===================================================================
   PALLBEARER — the patch library
   pallbearer_library.js

   The factory voices used to live in pallbearer.html as a literal, which
   meant the plugin had none and a person's own patches had nowhere to go.
   Now there is one file of factory patches, patches/factory.json, and two
   readers of it:

     the browser   pallbearer_sync.js embeds the JSON and this file into
                   pallbearer.html, which reads both at load
     the plugin    pallbearer_sync.js writes FactoryPatches.h from the same
                   JSON, and the processor offers it to the host as programs

   This file is everything the browser does with a library that is not
   drawing buttons: reading one (the factory, a file somebody hands it,
   whatever is in localStorage), writing one, and keeping a person's own
   patches. It has no DOM in it, so tests/pallbearer_library_test.js runs it
   under Node against the real core.

   ONE RULE, kept everywhere below: anything that arrives from outside this
   page (a file, localStorage, a link) goes through the core's sanitize(),
   and anything sanitize() had to change is said out loud through
   sanitizeReport()/describeReport(), the same importer the #p= link uses.
   A patch is never trusted because of where it was found. localStorage is
   outside too: another page on the same origin, an extension, or an older
   build of this page can all have written to it.

   No transcendentals (LAW 2 is not engaged), no closing script tag (LAW 3,
   checked by the sync), and every numeric guard is isFinite (LAW 5).
   =================================================================== */

var PBLib = (function () {
  'use strict';

  /* The core is found the way the page and Node each provide it: a global
     in the browser (the core-src embed is evaluated first), require() in
     Node. Looked up when called, never captured at load, so the order the
     page evaluates its embeds in cannot leave this holding nothing. */
  function core() {
    if (typeof PB !== 'undefined' && PB && PB.sanitize) return PB;
    if (typeof require === 'function') return require('./pallbearer_core.js');
    throw new Error('PALLBEARER core not loaded');
  }

  var FORMAT = 'pallbearer-patch-library';
  var VERSION = 1;
  var MAX_NAME = 48;          // a button label, not an essay
  var MAX_PATCHES = 256;      // a file with more is somebody else's problem
  var MAX_TEXT = 1 << 20;     // 1 MiB of JSON is ~3,000 patches; refuse past it
  var STORE_KEY = 'pallbearer.userPatches.v1';

  /* A name is shown on a button and in a list, and it is written into a
     JSON file and a C++ header. So: a string, no control characters, no
     angle brackets (the status line writes markup; every caller escapes
     too, so this is the second lock, not the only one), runs of
     whitespace folded, trimmed, cut to MAX_NAME. Returns '' when nothing
     usable is left, and the caller decides what that means. */
  function cleanName(s) {
    if (typeof s !== 'string') return '';
    var t = s.replace(/[\u0000-\u001f\u007f-\u009f\u2028\u2029<>]/g, ' ')
             .replace(/\s+/g, ' ').trim();
    if (t.length > MAX_NAME) t = t.slice(0, MAX_NAME).trim();
    return t;
  }

  function sameName(a, b) { return a.toLowerCase() === b.toLowerCase(); }

  /* The parameters that differ from the defaults, and only those. This is
     what a file and localStorage hold, the same shape the factory file and
     a #p= link use: a parameter left out means its default. */
  function delta(patch) {
    var P = core(), full = P.sanitize(patch), def = P.defaults(), out = {};
    for (var i = 0; i < P.PARAMS.length; i++) {
      var id = P.PARAMS[i].id;
      if (full[id] !== def[id]) out[id] = full[id];
    }
    return out;
  }

  /* One entry of a library, read with suspicion. Returns
     { entry: {name, patch} | null, note: '' | sentence }. `patch` is always
     the FULL sanitized patch, so whoever plays it needs nothing else. */
  function readEntry(e, i) {
    var P = core();
    if (!e || typeof e !== 'object' || Array.isArray(e))
      return { entry: null, note: 'entry ' + (i + 1) + ' is not a patch, skipped' };
    var name = cleanName(e.name) || ('Untitled ' + (i + 1));
    if (!e.patch || typeof e.patch !== 'object' || Array.isArray(e.patch))
      return { entry: null, note: '"' + name + '" carries no patch, skipped' };
    var rep = P.sanitizeReport(e.patch);
    return { entry: { name: name, patch: rep.patch },
             note: rep.clean ? '' : '"' + name + '": ' + P.describeReport(rep).replace(/\.$/, '') };
  }

  /* Names must be unique (case aside) inside a library, because a person
     picks a patch by name. A second "Slap" becomes "Slap (2)". */
  function uniqueName(name, taken) {
    var clash = function (n) {
      for (var i = 0; i < taken.length; i++) if (sameName(taken[i], n)) return true;
      return false;
    };
    if (!clash(name)) return name;
    for (var k = 2; k < 10000; k++) {
      var suffix = ' (' + k + ')';
      var cand = name.slice(0, MAX_NAME - suffix.length).trim() + suffix;
      if (!clash(cand)) return cand;
    }
    return name + ' ' + taken.length;   // unreachable in practice
  }

  /* readLibrary(obj): accept a library object, or the single-patch file the
     page has always exported ({instrument, version, patch}). Returns
       { ok, patches: [{name, patch}], notes: [sentences], error }
     `ok` false means nothing was taken and `error` says why. A library with
     some bad entries still loads the good ones, and `notes` names the rest.
     An unknown MAJOR version is refused rather than half-read, which is
     the rule the #p= reader and the plugin's saved state already follow. */
  function readLibrary(obj, fallbackName) {
    var r = { ok: false, patches: [], notes: [], error: '' };
    if (!obj || typeof obj !== 'object' || Array.isArray(obj)) {
      r.error = 'that is not a PALLBEARER patch file'; return r;
    }
    var list;
    if (obj.format === FORMAT) {
      var v = Number(obj.version);
      if (!isFinite(v) || Math.floor(v) !== VERSION) {
        r.error = 'that library is format version ' + String(obj.version).slice(0, 12) +
                  ', which this build does not know how to read';
        return r;
      }
      if (!Array.isArray(obj.patches)) { r.error = 'that library has no list of patches'; return r; }
      list = obj.patches;
    } else if (obj.instrument === 'PALLBEARER' && obj.patch && typeof obj.patch === 'object') {
      list = [{ name: (typeof obj.name === 'string' && obj.name) || fallbackName || 'Imported patch',
                patch: obj.patch }];
    } else {
      r.error = 'that is not a PALLBEARER patch file'; return r;
    }
    if (list.length > MAX_PATCHES) {
      r.notes.push('only the first ' + MAX_PATCHES + ' of ' + list.length + ' patches were read');
      list = list.slice(0, MAX_PATCHES);
    }
    var taken = [];
    for (var i = 0; i < list.length; i++) {
      var got = readEntry(list[i], i);
      if (got.note) r.notes.push(got.note);
      if (!got.entry) continue;
      var n = uniqueName(got.entry.name, taken);
      if (n !== got.entry.name) r.notes.push('"' + got.entry.name + '" appears twice, the second is "' + n + '"');
      got.entry.name = n;
      taken.push(n);
      r.patches.push(got.entry);
    }
    r.ok = true;
    return r;
  }

  /* The same, from text: what a dropped or chosen file gives. Refuses a
     file past MAX_TEXT before parsing it, so a huge file cannot stall the
     page inside JSON.parse. */
  function readLibraryText(text, fallbackName) {
    if (typeof text !== 'string') return { ok: false, patches: [], notes: [], error: 'that file could not be read as text' };
    if (text.length > MAX_TEXT) return { ok: false, patches: [], notes: [], error: 'that file is too large to be a patch library' };
    var obj;
    try { obj = JSON.parse(text); } catch (e) {
      return { ok: false, patches: [], notes: [], error: 'that file is not valid JSON' };
    }
    return readLibrary(obj, fallbackName);
  }

  /* writeLibrary: the file Export writes, and what localStorage holds.
     Deltas, not full patches, so a patch saved today still means "the
     default" for a parameter added tomorrow, exactly as a link does. */
  function writeLibrary(patches) {
    var out = [];
    for (var i = 0; i < patches.length; i++)
      out.push({ name: cleanName(patches[i].name) || ('Untitled ' + (i + 1)), patch: delta(patches[i].patch) });
    return { format: FORMAT, version: VERSION, instrument: 'PALLBEARER',
             coreVersion: core().VERSION, patches: out };
  }

  /* -------------------------------------------------------------------
     THE USER STORE. A person's own patches, in any object with getItem and
     setItem (localStorage in the page, a plain stub in the tests). Every
     read goes back through readLibrary, so a tampered or half-written
     entry is sanitized or dropped and never reaches the core as it was.
     Every write is caught: a full or disabled storage says so and changes
     nothing, rather than throwing into a click handler.

     `reserved` is the list of factory names. A user patch may not take one,
     because the page offers both side by side and two buttons with the
     same word on them that play different things is a trap.
     ------------------------------------------------------------------- */
  function createStore(storage, reserved, key) {
    key = key || STORE_KEY;
    reserved = (reserved || []).slice();

    function load() {
      var raw = null;
      try { raw = storage ? storage.getItem(key) : null; } catch (e) { raw = null; }
      if (raw === null || raw === undefined || raw === '') return { patches: [], notes: [] };
      var got = readLibraryText(String(raw));
      if (!got.ok) return { patches: [], notes: ['the saved patches could not be read (' + got.error + '); nothing was loaded'] };
      return { patches: got.patches, notes: got.notes };
    }
    function store(patches) {
      try { storage.setItem(key, JSON.stringify(writeLibrary(patches))); return ''; }
      catch (e) { return 'the browser refused to store it (' + (e && e.name ? e.name : 'storage error') + ')'; }
    }
    function find(patches, name) {
      for (var i = 0; i < patches.length; i++) if (sameName(patches[i].name, name)) return i;
      return -1;
    }
    function isReserved(name) {
      for (var i = 0; i < reserved.length; i++) if (sameName(reserved[i], name)) return true;
      return false;
    }

    return {
      key: key,
      list: function () { return load().patches; },
      notes: function () { return load().notes; },
      get: function (name) {
        var ps = load().patches, i = find(ps, cleanName(name));
        return i < 0 ? null : ps[i];
      },
      /* save over a patch of the same name if there is one; the page asks
         first. Returns { ok, name, replaced, error }. */
      save: function (name, patch) {
        var n = cleanName(name);
        if (!n) return { ok: false, error: 'a patch needs a name' };
        if (isReserved(n)) return { ok: false, error: '"' + n + '" is a factory patch; pick another name' };
        var ps = load().patches, i = find(ps, n);
        if (i < 0 && ps.length >= MAX_PATCHES) return { ok: false, error: 'the library is full (' + MAX_PATCHES + ' patches)' };
        var entry = { name: n, patch: core().sanitize(patch) };
        if (i >= 0) ps[i] = entry; else ps.push(entry);
        var err = store(ps);
        return err ? { ok: false, error: err } : { ok: true, name: n, replaced: i >= 0 };
      },
      rename: function (from, to) {
        var a = cleanName(from), b = cleanName(to);
        if (!b) return { ok: false, error: 'a patch needs a name' };
        if (isReserved(b)) return { ok: false, error: '"' + b + '" is a factory patch; pick another name' };
        var ps = load().patches, i = find(ps, a);
        if (i < 0) return { ok: false, error: 'there is no patch called "' + a + '"' };
        var j = find(ps, b);
        if (j >= 0 && j !== i) return { ok: false, error: 'there is already a patch called "' + ps[j].name + '"' };
        ps[i] = { name: b, patch: ps[i].patch };
        var err = store(ps);
        return err ? { ok: false, error: err } : { ok: true, name: b };
      },
      remove: function (name) {
        var ps = load().patches, i = find(ps, cleanName(name));
        if (i < 0) return { ok: false, error: 'there is no patch called "' + cleanName(name) + '"' };
        ps.splice(i, 1);
        var err = store(ps);
        return err ? { ok: false, error: err } : { ok: true };
      },
      /* Add everything a file brought, renaming on a clash rather than
         overwriting: an import never destroys a patch somebody already had.
         `incoming` is readLibrary's `patches`, already sanitized. */
      merge: function (incoming) {
        var ps = load().patches, taken = reserved.concat(ps.map(function (p) { return p.name; }));
        var added = [], notes = [];
        for (var i = 0; i < incoming.length; i++) {
          if (ps.length >= MAX_PATCHES) { notes.push('the library is full; ' + (incoming.length - i) + ' not added'); break; }
          var n = uniqueName(cleanName(incoming[i].name) || 'Imported patch', taken);
          if (n !== incoming[i].name) notes.push('"' + incoming[i].name + '" was already taken, so it is "' + n + '"');
          ps.push({ name: n, patch: core().sanitize(incoming[i].patch) });
          taken.push(n); added.push(n);
        }
        var err = store(ps);
        return err ? { ok: false, error: err, added: [], notes: notes } : { ok: true, added: added, notes: notes };
      },
      exportLibrary: function () { return writeLibrary(load().patches); }
    };
  }

  return {
    FORMAT: FORMAT,
    VERSION: VERSION,
    MAX_NAME: MAX_NAME,
    MAX_PATCHES: MAX_PATCHES,
    MAX_TEXT: MAX_TEXT,
    STORE_KEY: STORE_KEY,
    cleanName: cleanName,
    delta: delta,
    readLibrary: readLibrary,
    readLibraryText: readLibraryText,
    writeLibrary: writeLibrary,
    createStore: createStore
  };
})();

if (typeof module !== 'undefined' && module.exports) module.exports = PBLib;
