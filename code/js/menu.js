/* menu.js - on a phone the contents of a page fold up behind one line; and the menu "More" in the top bar. It is a plain details element, so it opens without a script; the script only closes it again. */
(function () {
  "use strict";
  document.querySelectorAll(".doc-nav").forEach(function (v) {
    var b = document.createElement("button"); b.type = "button"; b.className = "toc-b"; b.setAttribute("aria-expanded", "false"); b.textContent = v.getAttribute("aria-label") || "Contents"; v.insertBefore(b, v.firstChild); v.classList.add("fold");
    b.addEventListener("click", function () { b.setAttribute("aria-expanded", String(v.classList.toggle("open"))); });
    v.addEventListener("click", function (e) { if (e.target.closest("a[href^='#']")) { v.classList.remove("open"); b.setAttribute("aria-expanded", "false"); } });
  });
  var d = document.querySelector(".nav-d"); if (!d) return; var s = d.querySelector("summary");
  document.addEventListener("click", function (e) { if (d.open && !d.contains(e.target)) d.open = false; });
  document.addEventListener("keydown", function (e) { if (e.key === "Escape" && d.open) { d.open = false; s.focus(); } });
  d.addEventListener("focusout", function (e) { if (e.relatedTarget && !d.contains(e.relatedTarget)) d.open = false; });
  window.addEventListener("resize", function () { d.open = false; });
  window.addEventListener("pageshow", function () { d.open = false; });
})();
