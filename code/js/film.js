/* film.js - a figure plays only its own section of the one YouTube film of its project.
   Data on the poster link: data-yt the film, data-from first picture, data-to end, data-stop a whole second in the black after it.
   The player of YouTube comes with the first click and shows no time bar of its own, because that one covers the whole film; the bar below the picture covers the section.
   YouTube forgets its own end after a jump in time, so the script watches the time and stops there itself. */
(function () {
  "use strict";
  var all = [], api = 0, wait = [], DISK = !/^http/.test(location.protocol);
  function mmss(t) { t = Math.max(0, t); return Math.floor(t / 60) + ":" + ("0" + Math.floor(t % 60)).slice(-2); }
  function ready(then) {      // then(true) with the YouTube player API, then(false) when it can not be loaded
    if (window.YT && window.YT.Player) return then(true);
    wait.push(then); if (api) return; api = 1;
    function done(ok) { if (api === 2) return; api = ok ? 2 : 0; wait.splice(0).forEach(function (f) { f(ok); }); if (ok) return; var s = document.getElementById("yt-api"); if (s) s.remove(); }
    window.onYouTubeIframeAPIReady = function () { done(true); }; var s = document.createElement("script"); s.id = "yt-api"; s.src = "https://www.youtube.com/iframe_api"; s.onerror = function () { done(false); }; document.head.appendChild(s); setTimeout(function () { if (api === 1) done(false); }, 5000);
  }
  function Box(box) {
    var a = box.querySelector(".ytv"), bar = box.querySelector(".yt-s"); if (!a || !bar) return;
    var play = bar.querySelector(".play"), seek = bar.querySelector(".seek"), out = bar.querySelector(".pct"), full = bar.querySelector(".full"), note = document.createElement("p"), P = null, f = null, on = false, live = false, drag = false, timer = 0, late = 0, me = {}, job = 0;
    note.className = "yt-m"; note.hidden = true; note.setAttribute("role", "status"); note.innerHTML = "<span></span><a>Open it on YouTube</a>"; bar.parentNode.insertBefore(note, bar);
    function num(k) { return parseFloat(a.dataset[k]) || 0; }
    function show(t) { var n = num("to") - num("from"); t = Math.min(n, Math.max(0, t)); if (!drag) seek.value = Math.round(t * 20); seek.style.setProperty("--v", n ? seek.value / seek.max : 0); out.textContent = mmss(t) + " / " + mmss(n); seek.setAttribute("aria-valuetext", mmss(t) + " of " + mmss(n)); }
    function set(p) { on = p; play.setAttribute("aria-pressed", String(p)); }
    function watch(go) { clearInterval(timer); if (go) timer = setInterval(look, 80); }      // asks the player itself: a film that starts before the script listens sends no message
    function rest() { watch(false); set(false); if (P && live) P.pauseVideo(); if (f) f.style.display = "none"; a.hidden = false; late = 0; show(0); }      // the end: the still with its play button comes back
    function look() {
      if (!P || !live || drag) return; var t = P.getCurrentTime(), s = P.getPlayerState(); if (s === 0) return rest(); if (s === 1 && !on) { state({ data: 1 }); if (!on) return; } if (s === 2 && on) set(false); if (s !== 1) return;
      if (t >= num("to") - .06) return rest();
      if (t < num("from") - 6) return P.seekTo(num("from"), true);      // never into another section
      show(t - num("from"));
    }
    function state(e) { if (e.data === 1) { all.forEach(function (o) { if (o !== me) o.pause(); }); if (a.hidden) set(true); else P.pauseVideo(); } else if (e.data === 2) set(false); else if (e.data === 0) rest(); }
    function drop() { job++; watch(false); set(false); if (f) f.remove(); f = null; P = null; live = false; a.hidden = false; seek.max = Math.max(1, Math.round((num("to") - num("from")) * 20)); show(0); }
    function open(t) {
      var mine = ++job; a.classList.add("load");
      ready(function (ok) {
        a.classList.remove("load"); if (mine !== job) return;
        f = document.createElement("iframe"); f.className = "yt-f"; f.title = a.dataset.label; f.allow = "autoplay; encrypted-media; fullscreen; picture-in-picture"; f.allowFullscreen = true; f.referrerPolicy = "strict-origin-when-cross-origin";
        f.src = "https://www.youtube-nocookie.com/embed/" + a.dataset.yt + "?autoplay=1&rel=0&playsinline=1&start=" + Math.floor(t) + "&end=" + Math.ceil(num("stop")) + (ok ? "&controls=0&disablekb=1&fs=0&enablejsapi=1&origin=" + encodeURIComponent(location.origin) : "");
        a.hidden = true; a.parentNode.insertBefore(f, a); all.forEach(function (o) { if (o !== me) o.pause(); });
        if (ok) P = new window.YT.Player(f, { events: { onReady: function () { if (mine !== job) return; live = true; P.playVideo(); watch(true); }, onStateChange: function (e) { if (mine === job) state(e); }, onError: function () { if (mine === job) { drop(); say("YouTube cannot play this film here."); } } } });
      });
    }
    function say(t) { note.firstChild.textContent = t + " "; note.lastChild.href = a.href; note.hidden = false; }      // never a new window: the words stand on the still
    function go(t) {      // t: second of the film
      if (DISK) return say("YouTube plays only in a page with a web address, not in one opened as a file. Start preview_website.cmd in the folder of the website: then every film plays here.");
      note.hidden = true;
      if (!P || !live) { if (!f) open(t); return; }
      f.style.display = ""; a.hidden = true; P.seekTo(t, true); P.playVideo(); watch(true);
    }
    function toggle() { if (!f || !a.hidden) go(num("from") + (a.hidden ? 0 : late)); else if (P && live) { if (on) P.pauseVideo(); else P.playVideo(); } }
    me.pause = function () { if (P && live && on) P.pauseVideo(); }; me.a = a; me.go = function () { go(num("from") + late); }; all.push(me);
    play.addEventListener("click", toggle);
    seek.addEventListener("input", function () { drag = true; var t = seek.value / 20; seek.style.setProperty("--v", seek.value / seek.max); out.textContent = mmss(t) + " / " + mmss(num("to") - num("from")); });
    seek.addEventListener("change", function () { drag = false; var t = Math.min(seek.value / 20, num("to") - num("from") - .2); if (P && live && a.hidden) P.seekTo(num("from") + t, true); else late = t; show(t); });
    if (document.fullscreenEnabled) full.addEventListener("click", function () { if (document.fullscreenElement) document.exitFullscreen(); else box.requestFullscreen(); }); else full.hidden = true;
    var gal = box.closest(".fgal"); if (gal) gal.querySelectorAll(".g-line button").forEach(function (b) { b.addEventListener("click", function () {      // the line of thumbnails: site.js has changed the still, here comes the section
      note.hidden = true; ["from", "to", "stop"].forEach(function (k) { a.dataset[k] = b.dataset[k] || ""; }); bar.hidden = !b.dataset.yt; if (b.dataset.yt) a.href = "https://youtu.be/" + b.dataset.yt + "?t=" + Math.floor(num("from")); late = 0; drop();
    }); });
    drop();
  }
  document.querySelectorAll(".film-box").forEach(Box);
  document.addEventListener("click", function (e) {      // before site.js, which knows only whole films
    var a = e.target.closest && e.target.closest(".ytv[data-to]"); if (!a || !a.dataset.yt || e.ctrlKey || e.metaKey || e.shiftKey) return;
    var o = all.find(function (x) { return x.a === a; }); if (!o) return; e.preventDefault(); e.stopPropagation(); o.go();
  }, true);
})();
