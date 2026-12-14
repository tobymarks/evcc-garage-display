const reducedMotion = window.matchMedia("(prefers-reduced-motion: reduce)").matches;

// Kopf: wechselt durch echte Screenshots vom Gerät
const heroShots = [
  ["charging-dark", "Lädt mit 72 % Sonne"],
  ["solar-light", "Nur Sonne – 100 % vom Dach"],
  ["start-dark", "Genug Sonne – gleich geht's los"],
  ["fast-light", "Schnell: volle Leistung"],
  ["nocar-dark", "Kein Fahrzeug – 5,3 kW Überschuss"],
];
const heroImg = document.getElementById("hero-screen");
const heroCaption = document.getElementById("hero-caption");
const heroScreen = heroImg.closest(".shot-screen");

if (!reducedMotion) {
  // erst nach dem Laden der Seite vorladen, damit das Kopffoto Vorrang hat
  window.addEventListener("load", () => {
    heroShots.forEach(([name]) => {
      new Image().src = `img/${name}.png`;
    });
  });

  let heroIndex = 0;
  setInterval(() => {
    heroIndex = (heroIndex + 1) % heroShots.length;
    const [name, caption] = heroShots[heroIndex];
    heroScreen.classList.add("fade");
    setTimeout(() => {
      heroImg.src = `img/${name}.png`;
      heroImg.alt = caption;
      heroCaption.textContent = caption;
      heroScreen.classList.remove("fade");
    }, 350);
  }, 3600);
}

// Kopf: Lichtkarte über dem Foto. Das Video enthält nur Helligkeitsänderungen (Grau = unverändert) und
// wird per mix-blend-mode über das Foto gelegt. So bleibt das Bild scharf und nur die Schatten wandern.
// Nur in der breiten Ansicht: Die schmale zeigt einen anderen Bildausschnitt.
const heroFrame = document.querySelector(".top-shot .shot-frame");
const wideLayout = window.matchMedia("(min-width: 1001px)");
const saveData = Boolean(navigator.connection && navigator.connection.saveData);

function startLight() {
  if (!wideLayout.matches || heroFrame.querySelector(".shot-light")) return;

  const video = document.createElement("video");
  video.className = "shot-light";
  video.muted = true;
  video.loop = true;
  video.playsInline = true;
  video.disablePictureInPicture = true;
  video.tabIndex = -1;
  video.setAttribute("aria-hidden", "true");
  video.src = "img/hero-light.mp4";
  video.addEventListener("playing", () => video.classList.add("on"), { once: true });
  video.addEventListener("error", () => video.remove(), { once: true });
  heroFrame.insertBefore(video, heroFrame.querySelector(".shot-screen"));

  // nur abspielen, solange der Kopf zu sehen ist
  let inView = false;
  const sync = () => {
    if (inView && wideLayout.matches) video.play().catch(() => {});
    else video.pause();
  };
  new IntersectionObserver(([entry]) => {
    inView = entry.isIntersecting;
    sync();
  }).observe(heroFrame);
  wideLayout.addEventListener("change", sync);
}

if (heroFrame && !reducedMotion && !saveData && CSS.supports("mix-blend-mode", "overlay") && CSS.supports("width", "1cqw")) {
  if (document.readyState === "complete") startLight();
  else window.addEventListener("load", startLight, { once: true });
  wideLayout.addEventListener("change", startLight);
}

// Modi: Die Auswahl steuert Foto und Bildschirm über :has() in styles.css.
// Browser ohne :has() bekommen den gewählten Modus stattdessen als Attribut.
const modeLab = document.querySelector(".mode-lab");
if (modeLab && !CSS.supports("selector(:has(*))")) {
  const syncMode = () => {
    modeLab.dataset.mode = modeLab.querySelector("input:checked").value;
  };
  modeLab.addEventListener("change", syncMode);
  syncMode();
}

// Galerie: Hell/Dunkel umschalten
const gallery = document.getElementById("ansichten");
const buttons = gallery.querySelectorAll(".theme-switch button");

function setTheme(theme) {
  gallery.classList.toggle("light", theme === "light");
  buttons.forEach((b) => b.setAttribute("aria-pressed", String(b.dataset.theme === theme)));
  gallery.querySelectorAll("img[data-shot]").forEach((img) => {
    img.src = `img/${img.dataset.shot}-${theme}.png`;
  });
}

buttons.forEach((b) => b.addEventListener("click", () => setTheme(b.dataset.theme)));

// Firmware-Version aus dem Manifest anzeigen
fetch("firmware/manifest.json")
  .then((r) => (r.ok ? r.json() : null))
  .then((m) => {
    if (m?.version) document.querySelector("#fw-version code").textContent = m.version;
  })
  .catch(() => {});
