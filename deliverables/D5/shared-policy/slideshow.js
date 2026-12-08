/* Standalone presenter controls. Slide content and notes live in index.html. */
(() => {
  "use strict";

  const byId = id => document.getElementById(id);
  const deck = byId("deck");
  const stage = byId("stage");
  const slides = [...stage.querySelectorAll(".slide")];
  const previous = byId("previous");
  const next = byId("next");
  const overview = byId("overview-dialog");
  const help = byId("help-dialog");
  const notes = byId("notes-panel");
  const notesButton = byId("notes-button");
  const fullscreen = byId("fullscreen");
  const video = byId("gameplay-video");
  const placeholder = byId("video-placeholder");
  let current = 0;

  function indexFromHash() {
    let id;
    try { id = decodeURIComponent(location.hash.slice(1)); }
    catch { return 0; }
    return Math.max(0, slides.findIndex(slide => slide.id === id));
  }

  const overviewButtons = slides.map((slide, index) => {
    const button = document.createElement("button");
    const number = document.createElement("span");
    button.type = "button";
    number.className = "overview-number";
    number.textContent = String(index + 1).padStart(2, "0");
    button.append(number, document.getElementById(slide.getAttribute("aria-labelledby")).textContent);
    button.addEventListener("click", () => {
      overview.close();
      showSlide(index);
    });
    byId("slide-list").append(button);
    return button;
  });

  function showSlide(index, updateHash = true) {
    current = Math.max(0, Math.min(slides.length - 1, index));
    const activeSlide = slides[current];
    if (!activeSlide.contains(video) && !video.paused) video.pause();
    slides.forEach((slide, i) => {
      const active = i === current;
      if (!active && slide.contains(document.activeElement)) document.activeElement.blur();
      slide.hidden = !active;
      if (active) overviewButtons[i].setAttribute("aria-current", "step");
      else overviewButtons[i].removeAttribute("aria-current");
    });
    byId("slide-count").textContent = activeSlide.dataset.page;
    previous.disabled = current === 0;
    next.disabled = current === slides.length - 1;
    byId("progress").style.width = `${(current + 1) / slides.length * 100}%`;
    const heading = byId(activeSlide.getAttribute("aria-labelledby"));
    document.title = `Schola · D5 · ${heading.textContent}`;
    const source = activeSlide.querySelector(".speaker-notes");
    const seconds = Number(source.dataset.seconds);
    const time = `${Math.floor(seconds / 60)}:${String(seconds % 60).padStart(2, "0")}`;
    byId("notes-time").textContent = `${source.dataset.speaker} · ${time} speaking time`;
    byId("notes-text").textContent = source.textContent.trim();
    notes.scrollTop = 0;
    if (updateHash && location.hash !== `#${activeSlide.id}`) location.hash = activeSlide.id;

    // Load the optional recording only on the demo slide. A missing file leaves the placeholder intact.
    if (activeSlide.contains(video) && !video.hasAttribute("src")) video.src = video.dataset.src;
  }

  function fitDeck() {
    const scale = Math.min(deck.clientWidth / stage.offsetWidth, deck.clientHeight / stage.offsetHeight);
    stage.style.setProperty("--deck-scale", scale);
  }

  function toggleNotes(open = notes.hidden) {
    notes.hidden = !open;
    notesButton.setAttribute("aria-pressed", String(open));
    if (!open && notes.contains(document.activeElement)) notesButton.focus();
  }

  function openDialog(dialog) {
    toggleNotes(false);
    dialog.showModal();
    if (dialog === overview) overviewButtons[current].focus();
  }

  async function toggleFullscreen() {
    try {
      if (document.fullscreenElement) await document.exitFullscreen();
      else await document.documentElement.requestFullscreen();
    } catch {
      byId("status").textContent = "Fullscreen is unavailable. Use your browser’s fullscreen command.";
    }
  }

  video.addEventListener("loadedmetadata", () => {
    placeholder.hidden = true;
    video.hidden = false;
  });
  video.addEventListener("error", () => {
    video.hidden = true;
    placeholder.hidden = false;
  });
  previous.addEventListener("click", () => showSlide(current - 1));
  next.addEventListener("click", () => showSlide(current + 1));
  notesButton.addEventListener("click", () => toggleNotes());
  byId("close-notes").addEventListener("click", () => toggleNotes(false));
  byId("overview-button").addEventListener("click", () => openDialog(overview));
  byId("help-button").addEventListener("click", () => openDialog(help));
  fullscreen.addEventListener("click", toggleFullscreen);
  document.querySelectorAll("[data-close-dialog]").forEach(button => {
    button.addEventListener("click", () => button.closest("dialog").close());
  });
  document.addEventListener("fullscreenchange", () => {
    fullscreen.textContent = document.fullscreenElement ? "Exit fullscreen" : "Fullscreen";
    fitDeck();
  });
  if (!document.fullscreenEnabled) fullscreen.hidden = true;

  document.addEventListener("keydown", event => {
    if (event.defaultPrevented || event.ctrlKey || event.altKey || event.metaKey || overview.open || help.open) return;
    if (event.target.closest("video, input, textarea, select, [contenteditable]")) return;
    if (event.target.closest("button, a") && [" ", "Enter"].includes(event.key)) return;
    const key = event.key.toLowerCase();
    if (["arrowright", "arrowdown", "pagedown"].includes(key) || (key === " " && !event.shiftKey)) {
      event.preventDefault();
      showSlide(current + 1);
    } else if (["arrowleft", "arrowup", "pageup"].includes(key) || (key === " " && event.shiftKey)) {
      event.preventDefault();
      showSlide(current - 1);
    } else if (key === "home" || key === "end") {
      event.preventDefault();
      showSlide(key === "home" ? 0 : slides.length - 1);
    } else if (key === "o") openDialog(overview);
    else if (key === "n") toggleNotes();
    else if (key === "f") toggleFullscreen();
    else if (key === "?") openDialog(help);
    else if (key === "escape") toggleNotes(false);
  });

  window.addEventListener("hashchange", () => showSlide(indexFromHash(), false));
  window.addEventListener("resize", fitDeck);
  document.documentElement.classList.add("js");
  byId("controls").hidden = false;
  showSlide(indexFromHash(), false);
  fitDeck();
})();
