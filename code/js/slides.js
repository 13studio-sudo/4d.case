/* the gallery of an app page on a touch screen: a swipe over the big picture shows the next one, through the thumbnails of site.js. No arrows and no counter (13STUDIO, 26 December 2026) */
document.querySelectorAll(".app-shots .gal").forEach(function (g) {
  var th = Array.prototype.slice.call(g.querySelectorAll(".g-line a")), big = g.querySelector(".g-big"), x = null, moved = false;
  function at() { return Math.max(0, th.findIndex(function (a) { return a.hasAttribute("aria-current"); })); }
  function go(d) { th[(at() + d + th.length) % th.length].click(); }
  big.addEventListener("touchstart", function (e) { x = e.touches.length === 1 ? e.touches[0].clientX : null; moved = false; }, { passive: true });
  big.addEventListener("touchend", function (e) { if (x === null) return; var d = e.changedTouches[0].clientX - x; x = null; if (Math.abs(d) > 40) { moved = true; go(d < 0 ? 1 : -1); } });
  big.addEventListener("click", function (e) { if (moved) { e.preventDefault(); moved = false; } });
});
