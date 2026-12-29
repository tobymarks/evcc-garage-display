#include "ui.h"
#include "solar_views.h"

#include <lvgl.h>
#include <stdarg.h>

#include "config.h"
#include "charge_hints.h"
#include "deco.h"
#include "fw_version.h"
#include "icons.h"
#include "lang.h"
#include "timezones.h"
#include "touch_pin.h"

LV_FONT_DECLARE(font_16);
LV_FONT_DECLARE(font_18);
LV_FONT_DECLARE(font_22);
LV_FONT_DECLARE(font_24);
LV_FONT_DECLARE(font_26);
LV_FONT_DECLARE(font_32);
LV_FONT_DECLARE(font_big);
LV_FONT_DECLARE(font_icon_big);

static const lv_font_t* const TITLE_FONT = &font_26;  // Titel in der Kopfzeile

// Farben angelehnt an die evcc-Weboberfläche
struct Theme {
  lv_color_t bg, box, text, muted, activeBg, activeFg, pressed, solar, solarText, grid, warn, error, border, battery, feedIn;
};

static const Theme LIGHT = {
    // Grau und Grün dunkler als in evcc: Kontrast ≥ 4,5:1, damit es aus 2–3 m lesbar bleibt
    lv_color_hex(0xF3F3F7), lv_color_hex(0xFFFFFF), lv_color_hex(0x28293E), lv_color_hex(0x6E6F7C),
    lv_color_hex(0x28293E), lv_color_hex(0xFFFFFF), lv_color_hex(0xE4E4EC), lv_color_hex(0x0FDE41),
    lv_color_hex(0x078A2C), lv_color_hex(0x28293E), lv_color_hex(0xC26A00), lv_color_hex(0xD9380A),
    lv_color_hex(0xDCDCE4),
    // Akku und Einspeisung wie im Energiefluss von evcc (Einspeisung auf Hell im dunkleren Gelb)
    lv_color_hex(0x0BA631), lv_color_hex(0xF6BB0F),
};
// Dunkles Navy wie evcc ab 0.317
static const Theme DARK = {
    lv_color_hex(0x010322), lv_color_hex(0x151630), lv_color_hex(0xFFFFFF), lv_color_hex(0xB5B6C3),
    lv_color_hex(0xFFFFFF), lv_color_hex(0x010322), lv_color_hex(0x2A2C4C), lv_color_hex(0x0FDE41),
    lv_color_hex(0x0FDE41), lv_color_hex(0x93949E), lv_color_hex(0xFF9000), lv_color_hex(0xFC440F),
    lv_color_hex(0x33354F), lv_color_hex(0x0BA631), lv_color_hex(0xFAF000),
};

static const Theme* theme = &LIGHT;
static bool night = false;
static UiView lastView;
static bool hasLastView = false;

static ui::ModeCallback modeCb;
static ui::Callback settingsCb;
static ui::Callback messageTapCb;
static ui::SwipeCallback swipeCb;
static ui::Callback boostCb;
static ui::Callback vehicleCb;
static ui::LimitCallback limitCb;
static ui::Co2Callback co2Cb;
static ui::PriceCallback priceCb;
static ui::PlanCallback planCb;
static touchpin::Gate* touchPin;
enum class PinPage { Closed, Enroll, Confirm, Unlock, Disable };
static PinPage pinPage = PinPage::Closed;
static lv_obj_t *scrPin, *pinTitle, *pinStatus, *pinMask, *pinSubmit;
static char pinEntry[touchpin::MaxLength], pinFirst[touchpin::MaxLength];
static size_t pinLength, pinFirstLength;
static uint32_t pinInputAt;
static uint32_t pinGeneration;
static void openPin(PinPage page);
static void closePin();
static bool allowTouchChange() {
  if (!touchPin || touchPin->allows(lv_tick_get())) return true;
  openPin(PinPage::Unlock);
  return false;
}
static ui::PhasesCallback phasesCb;

// Raster für 480x480
static constexpr int MARGIN = 24;
static constexpr int HEADER_H = 64;
static constexpr int HEADER_MIN_W = 300;  // Mindestbreite der Titelfläche zum Drücken
static constexpr int TITLE_GAP = 16;      // Abstand des Titels zum nächsten Element rechts
static constexpr int SEG_H = 84;
static constexpr int SEG_Y = 480 - MARGIN - SEG_H;  // Modusumschalter unten
static constexpr int LOADPOINT_SEG_H = 72;
static constexpr int LOADPOINT_SEG_BOTTOM = 16;
static constexpr int SOLAR_DOTS_RESERVE = 12;
static constexpr int STOP_HINT_RESERVE = 24;
static constexpr int STOP_HINT_GAP = 10;  // auch oberhalb der Schneehaube auf der Modusleiste
static constexpr uint32_t STOP_HOLD_MS = 3000;
static constexpr int MODE_DRAG_PX = 10;
static constexpr int CONTENT_W = 480 - 2 * MARGIN;
static constexpr int BAR_H = 40;   // Energiebalken wie in evcc, Werte stehen im Balken
static constexpr int BAR_PAD = 6;  // Mindestabstand des Werts zum Rand seines Abschnitts
static constexpr int TILE_GAP = 12;
static constexpr int TILE_H = 64;
static constexpr int DOT = 10;
static constexpr int DOTS_BOTTOM = 6;
static constexpr int DOTS_GAP = 4;
static constexpr int BOOST_PAD_H = 12;  // Innenabstand der Akku-Anzeige als Boost-Knopf
static constexpr int BOOST_PAD_V = 4;
static constexpr int LIMIT_GAP = 14;  // Abstand zwischen Fahrzeug und Ladelimit
static constexpr int LIMIT_PAD = 14;
static constexpr int SLIDE_PX = 48;  // Weg der Inhalte beim Wechsel des Ladepunkts

// Solarseite: Balken je Stunde, mindestens 6–20 Uhr, im Sommer so weit wie die Sonne reicht
static constexpr int CHART_H = 84;
static constexpr int CHART_MAX = 24;
static constexpr int CHART_AXIS = 8;        // Beschriftung alle drei Stunden
static constexpr int CHART_MIN = 4;         // Stummel für Stunden ohne Erzeugung
static constexpr float CHART_NONE = 0.05f;  // kWh, darunter gilt eine Stunde als leer
static constexpr int PLANT_TRACK_H = 8;
static constexpr int PLANT_GAP = 10;
static int plantRowH() { return font_24.line_height + 5 + PLANT_TRACK_H; }  // Name und Wert, darunter der Balken
static constexpr int CIRCUIT_TRACK_H = 18;
static constexpr int CIRCUIT_INDENT = 16;
static constexpr int CIRCUIT_RIGHT_PAD = 8;
static constexpr int CIRCUIT_ROW_GAP = 10;

// Hauptbildschirm
static lv_obj_t* scrMain;
static lv_obj_t* header;  // Fläche um den Titel (lange drücken → Einstellungen)
static lv_obj_t* lblTitle;
static lv_obj_t* mid;
static lv_obj_t* overviewBody;
static lv_obj_t* overviewCaption;
static lv_obj_t* overviewName[overview::ROWS];
static lv_obj_t* overviewStatus[overview::ROWS];
static lv_obj_t* overviewPower[overview::ROWS];
static lv_obj_t* dots;
static lv_obj_t* dot[MAX_DISPLAY_PAGES];
static lv_obj_t* lblIcons;
static lv_obj_t* btnBattery;  // Hülle um die Akku-Anzeige; mit Battery Boost ein Knopf
static lv_obj_t* lblBattery;
static lv_obj_t* lblClock;
static lv_obj_t* contPower;
static lv_obj_t* lblPower;
static lv_obj_t* lblUnit;
static lv_obj_t* lblBolt;
static lv_obj_t* contIdle;
static lv_obj_t* lblIdleIcon;
static lv_obj_t* lblIdleText;
static lv_obj_t* rowVehicle;  // Fahrzeug und Ladelimit nebeneinander
static lv_obj_t* btnVehicle;  // Hülle um die Fahrzeugzeile; antippen wechselt das Fahrzeug
static lv_obj_t* lblVehicle;
static lv_obj_t* btnLimit;    // Ladelimit oder gemeinsame Lade-Einstellungen
static lv_obj_t* lblLimit;
static lv_obj_t* lblStatus;
static lv_obj_t* barBlock;
static lv_obj_t* barBg;
// Abschnitte wie im Energiefluss von evcc: Netzbezug, Sonne, Akku entlädt, Einspeisung
enum FlowPart { FLOW_GRID, FLOW_SUN, FLOW_BATTERY, FLOW_FEEDIN, FLOW_COUNT };
static lv_obj_t* flowPart[FLOW_COUNT];
static lv_obj_t* flowLbl[FLOW_COUNT];
// Solarseite: Stundenbalken und Anlagenzeilen sind je ein Objekt, das sich selbst zeichnet.
// Einzelne Objekte je Balken kosteten rund 19 KB internen RAM – auch bei ausgeschalteter Seite.
static lv_obj_t* chartBlock;
struct ChartBar {
  int16_t x, height, filled;  // filled: bisher Erzeugtes der laufenden Stunde über ihrer Prognose, 0 = keins
  bool solid;                 // vergangene Stunde mit Erzeugung
};
static struct {
  int count, width;
  ChartBar bar[CHART_MAX];
  int axisCount;
  int16_t axisX[CHART_AXIS];
  char axisText[CHART_AXIS][4];
} chartModel;
static lv_obj_t* plantsBlock;
static struct {
  int count;
  char name[MAX_PV_PLANTS][32];  // gekürzt, falls zu lang
  char value[MAX_PV_PLANTS][16];
  int16_t filled[MAX_PV_PLANTS];
} plantModel;
static lv_obj_t* circuitsViewport;
static lv_obj_t* circuitsBlock;
struct CircuitRow {
  char name[circuit::CIRCUIT_TEXT_LEN];
  char actual[2][16];
  char maximum[2][16];
  float ratio[2];
  uint8_t depth;
  bool overflow;
};
static struct {
  int count, rowHeight;
  int actualWidth, maximumWidth, separatorWidth, unitGap, unitWidth;
  bool live;
  CircuitRow rows[circuit::MAX_CIRCUITS + 1];
} circuitModel;
static lv_obj_t* tiles;
static lv_obj_t* tile[3];
static lv_obj_t* tileLabel[3];
static lv_obj_t* tileValue[3];
// Beschriftungen wie in evcc: klein, grau, in Großbuchstaben
static lv_obj_t* segBg;
static lv_obj_t* lblStopHint;
static lv_obj_t* seg[3];
static lv_obj_t* segLbl[3];
static lv_obj_t* segSub[3];
static struct {
  bool active = false;
  bool stopArmed = false;
  uint32_t started = 0;
  lv_point_t origin{};
} modePress;
static const ChargeMode SEG_MODES[3] = {ChargeMode::Smart, ChargeMode::Slow, ChargeMode::Fast};
// Nur Text wie in evcc, dazu eine Zeile, die sagt, was der Modus tut.
// "Smart" heißt wie in evcc; "Langsam" ist Smart mit "Immer laden".
static const char* SEG_TEXT[3] = {TR_KEY("Smart"), TR_KEY("Langsam"), TR_KEY("Schnell")};
static const char* SEG_SUB[3] = {TR_KEY("nur Sonne"), TR_KEY("lädt immer"), TR_KEY("volle Leistung")};

// Saisonale Deko (deco.h): Antippen der Ladeleistung zeigt sie ein paar Sekunden lang in Rentierstärken (wie PS)
static constexpr uint32_t RS_MS = 5000;
static constexpr float RS_W = 735.5f;
static bool rsActive = false;
static uint32_t rsStart;
static lv_timer_t* rsTimer;
static constexpr int STAR_EXT = 14;  // so weit ragt der Stern samt Schein über den Tagesverlauf hinaus

// Weihnachtsgruß (ui::askDeco): Karte von der großen Zahl bis zur Unterkante der Modusleiste – was darunter steht,
// verschwindet ganz, statt angeschnitten hervorzuschauen; die Statuszeile direkt unter der Zahl blendet sie dafür aus.
// Darüber bleibt die Anzeige samt Deko leicht abgedunkelt sichtbar: Man sieht, worüber man entscheidet.
// Antippen daneben schließt ohne Antwort. Knapp gehalten (gut 200 px), damit sie auch unter eine tief stehende Zahl passt.
static constexpr int ASK_PAD = 20;
static constexpr int ASK_BTN_H = 60;
static constexpr int ASK_GAP = 12;
// Abstand zur Unterkante der großen Zahl (das Komma reicht bis dorthin); die Schneehaube ragt 5 px hinauf
static constexpr int ASK_CLEAR = 12;
static constexpr lv_opa_t ASK_SCRIM = LV_OPA_30;
static constexpr uint32_t ASK_TIMEOUT_MS = 60000;
static lv_obj_t* ask;  // ganzer Bildschirm: fängt Berührungen ab
static lv_obj_t* askCard;
static lv_obj_t* lblAskTitle;
static lv_obj_t* lblAskText;
static lv_obj_t* btnAsk[2];  // 0 = Ausschalten, 1 = Behalten
static lv_obj_t* lblAsk[2];
static lv_timer_t* askTimer;
static int askNatural;  // Höhe der Karte nach ihrem Inhalt
static ui::DecoCallback decoCb;

// Hinweisbildschirm
// Auswahl des Ladelimits: liegt über dem Hauptbildschirm
static constexpr int PICK_MAX = 10;
static constexpr int PICK_GAP = 12;
static constexpr int PICK_TOP = 112;
static constexpr int PICK_CANCEL_H = 64;
static constexpr uint32_t PICK_TIMEOUT_MS = 30000;  // ohne Auswahl schließt sie sich wieder
static const float PICK_SOC[] = {50, 60, 70, 80, 90, 100};
static const float PICK_ENERGY[] = {5, 10, 15, 20, 30, 40, 50, 60, 0};  // kWh, 0 = kein Limit
static lv_obj_t* picker;
static lv_obj_t* lblPickTitle;
static lv_obj_t* lblPickSub;
static lv_obj_t* lblPickLimitInfo;
static lv_obj_t* pickBtn[PICK_MAX];
static lv_obj_t* pickLbl[PICK_MAX];
static lv_obj_t* btnPickCancel;
static lv_obj_t* lblPickCancel;
static lv_timer_t* pickTimer;
enum class Picker { Closed, Charging, Limit, Co2, Price, Phases, Plan };
static Picker pickPage = Picker::Closed;
static bool pickFromCharging = false;
static bool pickerEnergy = false;  // Auswahl in kWh statt in Prozent
static double co2Before;
static int co2Draft;
static bool co2Edited;
static chargeplan::Plan planBefore, planDraft;
static bool planNone;  // „Kein Plan“ gewählt; Abfahrt und Ziel im Entwurf bleiben dabei stehen
static char planVehicle[VEHICLE_NAME_LEN];
static uint8_t planLoadpoint;
static constexpr int PLAN_MINUTES[] = {-60, -15, 15, 60};
static constexpr int PLAN_SOC[] = {-10, -5, 5, 10}, PLAN_ENERGY[] = {-10, -1, 1, 10};
static constexpr int PLAN_NONE = 8, PLAN_SAVE = 9;  // Tasten hinter Abfahrt und Ziel
static pricelimit::Limit priceBefore;
static int priceDraft;  // Tausendstel der Hauptwährung oder pricelimit::NONE
static bool priceEdited;
static constexpr int PRICE_NONE = 6, PRICE_SAVE = 7;  // Tasten hinter den sechs Schritten
static constexpr int PHASE_OPTIONS[] = {0, 1, 3};
static int phaseBefore;
static uint8_t phaseLoadpoint;
static constexpr int CO2_STEPS[] = {-100, -10, -1, 100, 10, 1};
static constexpr int CO2_SAVE = sizeof(CO2_STEPS) / sizeof(CO2_STEPS[0]);

static lv_obj_t* scrMsg;
static lv_obj_t* lblMsgIcon;
static lv_obj_t* lblMsgTitle;
static lv_obj_t* lblMsgText;
static lv_obj_t* lblMsgVersion;
static lv_obj_t* infoShade;
static lv_indev_t* infoInput;
static lv_point_t headerOrigin{0, -1};  // ungültig, bis eine Berührung oben beginnt
static uint32_t headerPressAt;
static bool askOpen();

// Gleiche Vorschubbreite für die Ziffern in Uhr und Hausakku-Anzeige.
static bool headerGlyph(const lv_font_t*, lv_font_glyph_dsc_t* glyph, uint32_t letter, uint32_t next) {
  if (!font_26.get_glyph_dsc(&font_26, glyph, letter, next)) return false;
  if (letter >= '0' && letter <= '9') {
    constexpr int digitWidth = 18;  // breiteste Ziffer der 26er-Schrift („4“)
    glyph->ofs_x += (digitWidth - glyph->adv_w) / 2;
    glyph->adv_w = digitWidth;
  }
  return true;
}

static lv_obj_t* makeLabel(lv_obj_t* parent, const lv_font_t* font) {
  lv_obj_t* l = lv_label_create(parent);
  lv_obj_set_style_text_font(l, font, 0);
  lv_label_set_text(l, "");
  return l;
}

static lv_obj_t* makeBox(lv_obj_t* parent) {
  lv_obj_t* o = lv_obj_create(parent);
  lv_obj_remove_style_all(o);
  lv_obj_remove_flag(o, LV_OBJ_FLAG_SCROLLABLE);
  return o;
}

static void formatDecimal(char* buf, size_t len, float value) {
  snprintf(buf, len, "%.1f", value);
  for (char* p = buf; *p; p++)
    if (*p == '.') *p = lang::decimal();
}

static void formatDuration(char* buf, size_t len, uint32_t seconds) {
  snprintf(buf, len, "%u:%02u h", (unsigned)(seconds / 3600), (unsigned)((seconds / 60) % 60));
}

static void formatCountdown(char* buf, size_t len, uint32_t seconds) {
  snprintf(buf, len, "%u:%02u", (unsigned)(seconds / 60), (unsigned)(seconds % 60));
}

static bool canStop(const UiView& v) {
  return !v.readOnly && !v.solar && !v.overview && !v.loadManagement && v.wifiConnected && !v.stale && v.state.valid &&
         v.pendingMode == ChargeMode::None &&
         v.state.mode != ChargeMode::None && v.state.mode != ChargeMode::Off;
}

static void onSegment(lv_event_t* e) {
  if (lastView.overview) return;
  switch (lv_event_get_code(e)) {
    case LV_EVENT_PRESSED: {
      lv_indev_t* input = lv_indev_active();
      if (!input) break;
      modePress.active = true;
      modePress.stopArmed = canStop(lastView);
      modePress.started = lv_tick_get();
      lv_indev_get_point(input, &modePress.origin);
      break;
    }
    case LV_EVENT_PRESSING: {
      if (!modePress.active) break;
      lv_point_t point;
      lv_indev_get_point(lv_indev_active(), &point);
      lv_area_t bounds;
      lv_obj_get_coords(lv_event_get_target_obj(e), &bounds);
      if (abs(point.x - modePress.origin.x) >= MODE_DRAG_PX ||
          abs(point.y - modePress.origin.y) >= MODE_DRAG_PX ||
          point.x < bounds.x1 || point.x > bounds.x2 || point.y < bounds.y1 || point.y > bounds.y2) {
        modePress.active = false;
      } else if (lv_tick_elaps(modePress.started) >= STOP_HOLD_MS) {
        // Auch einen nicht verfügbaren Ladestopp verbrauchen: Loslassen ist kein Moduswechsel.
        modePress.active = false;
        if (modePress.stopArmed && canStop(lastView) && modeCb && allowTouchChange()) modeCb(ChargeMode::Off);
      }
      break;
    }
    case LV_EVENT_CLICKED: {
      const bool tap = modePress.active && lv_tick_elaps(modePress.started) < STOP_HOLD_MS;
      modePress.active = false;
      if (tap && modeCb && allowTouchChange()) modeCb(SEG_MODES[(intptr_t)lv_event_get_user_data(e)]);
      break;
    }
    case LV_EVENT_PRESS_LOST:
      modePress.active = false;
      break;
    default:
      break;
  }
}

static void onHeaderLongPress(lv_event_t*) {
  if (lastView.overview && lastView.readOnly) return;
  if (!allowTouchChange()) return;
  if (touchPin && !touchPin->allowsPortal()) openPin(PinPage::Disable);
  else if (settingsCb) settingsCb();
}

static void onHeaderShortClick(lv_event_t*) {
  if (!touchPin) return;
  // Einrichten nur nach Freigabe in den Web-Einstellungen: Eine vergessene PIN löscht nur der USB-Reset
  if (touchPin->allowsPortal()) {
    if (lastView.pinSetup) openPin(PinPage::Enroll);
  } else if (!touchPin->allows(lv_tick_get())) {
    openPin(PinPage::Unlock);
  }
}

static void setTranslateX(void* o, int32_t v) {
  lv_obj_set_style_translate_x((lv_obj_t*)o, v, 0);
}

static void setOpa(void* o, int32_t v) { lv_obj_set_style_opa((lv_obj_t*)o, v, 0); }

// Neuer Ladepunkt: Titel und Mitte gleiten aus der Wischrichtung herein
static void slideIn(int dir, bool overview) {
  for (lv_obj_t* o : {lblTitle, overview ? overviewBody : mid}) {
    lv_anim_t a;
    lv_anim_init(&a);
    lv_anim_set_var(&a, o);
    lv_anim_set_duration(&a, 220);
    lv_anim_set_path_cb(&a, lv_anim_path_ease_out);
    lv_anim_set_exec_cb(&a, setTranslateX);
    lv_anim_set_values(&a, dir * SLIDE_PX, 0);
    lv_anim_start(&a);
    lv_anim_set_exec_cb(&a, setOpa);
    lv_anim_set_values(&a, LV_OPA_0, LV_OPA_COVER);
    lv_anim_start(&a);
  }
}

// Am ersten bzw. letzten Ladepunkt kurz anstoßen, damit man sieht, dass es nicht weitergeht
static void bounce(int dir) {
  lv_anim_t a;
  lv_anim_init(&a);
  lv_anim_set_var(&a, lastView.overview ? overviewBody : mid);
  lv_anim_set_exec_cb(&a, setTranslateX);
  lv_anim_set_duration(&a, 120);
  lv_anim_set_playback_duration(&a, 160);
  lv_anim_set_path_cb(&a, lv_anim_path_ease_out);
  lv_anim_set_values(&a, 0, -dir * 20);
  lv_anim_start(&a);
}

static void closeFirmwareInfo() {
  headerOrigin.y = -1;
  if (!infoShade) return;
  // Auch beim Ausschalten der Option mit Finger auf der Karte nicht in die Ansicht darunter klicken.
  if (infoInput) {
    if (lv_indev_get_state(infoInput) == LV_INDEV_STATE_PRESSED) lv_indev_wait_release(infoInput);
  } else {
    // The test preview has no opening touch; consume any pointer still on the shade.
    for (auto* p = lv_indev_get_next(nullptr); p; p = lv_indev_get_next(p)) {
      if (lv_indev_get_type(p) == LV_INDEV_TYPE_POINTER && lv_indev_get_state(p) == LV_INDEV_STATE_PRESSED)
        lv_indev_wait_release(p);
    }
  }
  lv_obj_delete(infoShade);
  infoShade = nullptr;
  infoInput = nullptr;
  deco::setCovered(false);
}

static void showFirmwareInfo(lv_indev_t* input) {
  infoInput = input;
  infoShade = makeBox(scrMain);
  lv_obj_set_size(infoShade, LV_PCT(100), LV_PCT(100));
  lv_obj_remove_flag(infoShade, LV_OBJ_FLAG_GESTURE_BUBBLE);
  lv_obj_set_style_bg_color(infoShade, lv_color_black(), 0);
  lv_obj_set_style_bg_opa(infoShade, LV_OPA_80, 0);
  lv_obj_t* card = makeBox(infoShade);
  lv_obj_set_size(card, 400, 220);
  lv_obj_center(card);
  lv_obj_set_style_radius(card, 16, 0);
  lv_obj_set_style_bg_color(card, theme->box, 0);
  lv_obj_set_style_bg_opa(card, LV_OPA_COVER, 0);
  lv_obj_set_style_text_color(card, theme->text, 0);
  auto* title = makeLabel(card, &font_24);
  lv_label_set_text_static(title, tr("Installierte Display-Firmware"));
  lv_obj_align(title, LV_ALIGN_TOP_MID, 0, 25);
  auto* version = makeLabel(card, &font_24);
  lv_label_set_text_static(version, FW_VERSION);
  lv_obj_align(version, LV_ALIGN_TOP_MID, 0, 77);
  auto* close = makeBox(card);
  lv_obj_set_size(close, 208, 60);
  lv_obj_align(close, LV_ALIGN_BOTTOM_MID, 0, -20);
  lv_obj_set_style_radius(close, 12, 0);
  lv_obj_set_style_bg_color(close, theme->activeBg, 0);
  lv_obj_set_style_bg_opa(close, LV_OPA_COVER, 0);
  lv_obj_set_style_text_color(close, theme->activeFg, 0);
  auto* caption = makeLabel(close, &font_24);
  lv_label_set_text_static(caption, tr("Schließen"));
  lv_obj_center(caption);
  if (input) lv_obj_add_event_cb(close, [](lv_event_t*) { closeFirmwareInfo(); }, LV_EVENT_CLICKED, nullptr);
  else lv_obj_remove_flag(close, LV_OBJ_FLAG_CLICKABLE);
  deco::setCovered(true);
}

void ui::notePointerDown(lv_indev_t* input, int x, int y) {
  headerOrigin.y = -1;
  if (!lastView.firmwareInfo || lv_screen_active() != scrMain || infoShade || pickPage != Picker::Closed || askOpen()) return;
  // Dieselbe Drehung von Panel- zu Bildschirmkoordinaten wie im LVGL-Pointer.
  auto* disp = lv_indev_get_display(input);
  const int w = lv_display_get_horizontal_resolution(disp);
  const int h = lv_display_get_vertical_resolution(disp);
  switch (lv_display_get_rotation(disp)) {
    case LV_DISPLAY_ROTATION_90:  headerOrigin = {w - 1 - y, x}; break;
    case LV_DISPLAY_ROTATION_180: headerOrigin = {w - 1 - x, h - 1 - y}; break;
    case LV_DISPLAY_ROTATION_270: headerOrigin = {y, h - 1 - x}; break;
    default:                      headerOrigin = {x, y}; break;
  }
  headerPressAt = lv_tick_get();
}

static void onGesture(lv_event_t*) {
  modePress.active = false;
  if (!hasLastView) return;
  lv_indev_t* indev = lv_indev_active();
  if (!indev) return;
  const lv_dir_t dir = lv_indev_get_gesture_dir(indev);
  if (dir == LV_DIR_BOTTOM && lastView.firmwareInfo && !infoShade && pickPage == Picker::Closed && !askOpen() &&
      headerOrigin.y >= 0 && headerOrigin.y < HEADER_H && lv_tick_elaps(headerPressAt) < 500) {
    lv_point_t p;
    lv_indev_get_point(indev, &p);
    if (p.y - headerOrigin.y > 2 * abs(p.x - headerOrigin.x)) {
      headerOrigin.y = -1;
      lv_indev_wait_release(indev);  // weder Titeltipp (PIN) noch Boost-Klick beim Loslassen
      showFirmwareInfo(indev);
      return;
    }
  }
  if (lastView.pageCount < 2) return;
  if (dir != LV_DIR_LEFT && dir != LV_DIR_RIGHT) return;
  lv_indev_wait_release(indev);  // kein Klick auf eine Modustaste, wenn das Wischen dort begann
  const int delta = dir == LV_DIR_LEFT ? 1 : -1;
  const int next = lastView.page + delta;
  if (next < 0 || next >= lastView.pageCount)
    bounce(delta);
  else if (swipeCb)
    swipeCb(delta);
}

// Icon neben der großen Zahl: Blitz beim Laden, Sonne beim Überschuss ohne Fahrzeug.
// Die Glyphen haben breite Ränder: näher an "kW" rücken und optisch auf die Grundlinie stellen.
static void setBigIcon(const char* icon) {
  const bool sun = !strcmp(icon, ICON_SUN);
  const int lh = font_icon_big.line_height;
  lv_label_set_text(lblBolt, icon);
  lv_obj_set_style_margin_left(lblBolt, sun ? -lh / 8 : -lh / 5, 0);
  lv_obj_set_style_pad_bottom(lblBolt, font_big.base_line - font_icon_big.base_line + (sun ? lh / 12 : lh / 9), 0);
}

static void onBatteryClicked(lv_event_t*) {
  if (boostCb && !lastView.overview && allowTouchChange()) boostCb();
}

static void onVehicleClicked(lv_event_t*) {
  if (vehicleCb && !lastView.overview && allowTouchChange()) vehicleCb();
}

static void renderPicker();
static bool limitShown(const UiView& v);

static void closePicker() {
  if (pickPage == Picker::Closed) return;
  pickPage = Picker::Closed;
  lv_obj_add_flag(picker, LV_OBJ_FLAG_HIDDEN);
  deco::setCovered(false);
  lv_timer_pause(pickTimer);
}

static bool askOpen() { return ask && !lv_obj_has_flag(ask, LV_OBJ_FLAG_HIDDEN); }

static void closeAsk() {
  if (!askOpen()) return;
  lv_obj_add_flag(ask, LV_OBJ_FLAG_HIDDEN);
  lv_obj_set_style_opa(lblStatus, LV_OPA_COVER, 0);
  lv_timer_pause(askTimer);
}

static void clearPinEntry() {
  touchpin::wipe(pinEntry, sizeof(pinEntry));
  pinLength = 0;
  lv_label_set_text(pinMask, "");
}

static void closePin() {
  if (!ui::pinDialogOpen()) return;
  pinPage = PinPage::Closed;
  clearPinEntry();
  touchpin::wipe(pinFirst, sizeof(pinFirst));
  pinFirstLength = 0;
  lv_screen_load(scrMain);
  lv_obj_delete(scrPin);
  scrPin = nullptr;
}

static void pinKey(lv_event_t* e) {
  const intptr_t key = (intptr_t)lv_event_get_user_data(e);
  const uint32_t now = lv_tick_get();
  if (now - pinInputAt >= touchpin::IdleMs) return closePin();
  pinInputAt = now;
  if (key == 0) return closePin();
  if (pinPage == PinPage::Disable && !touchPin->allows(now)) return closePin();
  if (key != -1) {
    if (key == -2) {
      if (pinLength) pinEntry[--pinLength] = 0;
    } else if (pinLength < touchpin::MaxLength) {
      pinEntry[pinLength++] = (char)key;
    }
    char mask[touchpin::MaxLength + 1]{};
    memset(mask, '*', pinLength);
    lv_label_set_text(pinMask, mask);
    return;
  }

  using touchpin::Result;
  Result result = Result::Invalid;
  if (pinPage == PinPage::Enroll && touchpin::valid(pinEntry, pinLength)) {
    memcpy(pinFirst, pinEntry, pinLength);
    pinFirstLength = pinLength;
    pinPage = PinPage::Confirm;
    clearPinEntry();
    lv_label_set_text(pinTitle, tr("Touch-PIN bestätigen"));
    lv_label_set_text(pinStatus, tr("Dieselbe PIN erneut eingeben."));
    return;
  }
  if (pinPage == PinPage::Confirm) {
    if (pinLength == pinFirstLength && !memcmp(pinEntry, pinFirst, pinLength))
      result = touchPin->enroll(pinEntry, pinLength);
    else {
      clearPinEntry();
      lv_label_set_text(pinStatus, tr("Die PINs stimmen nicht überein."));
      return;
    }
  } else if (pinPage == PinPage::Unlock) {
    result = touchPin->unlock(pinEntry, pinLength, now);
  } else if (pinPage == PinPage::Disable) {
    result = touchPin->disable(pinEntry, pinLength, now);
    if (result == Result::Wrong) {
      pinPage = PinPage::Unlock;
      lv_label_set_text(pinTitle, tr("Touch entsperren"));
      lv_label_set_text(pinSubmit, "OK");
    }
  }
  if (result == Result::Ok) return closePin();
  clearPinEntry();
  const char* message = tr("6–10 Zeichen: 0–9, * und #");
  if (result == Result::Fault) message = tr("PIN-Speicher nicht verfügbar.");
  if (result == Result::Wrong) message = tr("Falsche PIN. 5 Sekunden warten.");
  if (result == Result::Wait) message = tr("Bitte 5 Sekunden warten.");
  lv_label_set_text(pinStatus, message);
}

static lv_obj_t* addPinKey(const char* label, intptr_t key, int x, int y, int width, int height) {
  lv_obj_t* button = makeBox(scrPin);
  lv_obj_add_flag(button, LV_OBJ_FLAG_CLICKABLE);
  lv_obj_set_pos(button, x, y);
  lv_obj_set_size(button, width, height);
  lv_obj_set_style_radius(button, 10, 0);
  lv_obj_set_style_bg_color(button, theme->box, 0);
  lv_obj_set_style_bg_opa(button, LV_OPA_COVER, 0);
  lv_obj_add_event_cb(button, pinKey, LV_EVENT_SHORT_CLICKED, (void*)key);
  lv_obj_t* text = makeLabel(button, key > 0 ? &font_22 : &font_18);
  lv_label_set_text(text, label);
  lv_obj_center(text);
  return text;
}

static void openPin(PinPage page) {
  if (!touchPin || ui::pinDialogOpen() || lv_screen_active() != scrMain) return;
  closePicker();
  closeAsk();
  modePress.active = false;
  if (lv_indev_t* input = lv_indev_active()) lv_indev_wait_release(input);
  pinPage = page;
  pinInputAt = lv_tick_get();
  scrPin = lv_obj_create(nullptr);
  lv_obj_remove_flag(scrPin, LV_OBJ_FLAG_SCROLLABLE);
  lv_obj_set_style_bg_color(scrPin, theme->bg, 0);
  lv_obj_set_style_bg_opa(scrPin, LV_OPA_COVER, 0);  // ohne Theme durchsichtig: sonst bleiben Reste stehen
  lv_obj_set_style_text_color(scrPin, theme->text, 0);
  pinTitle = makeLabel(scrPin, &font_26);
  lv_label_set_text(pinTitle, page == PinPage::Enroll ? tr("Touch-PIN einrichten") :
                                  page == PinPage::Disable ? tr("Touch-PIN ausschalten") : tr("Touch entsperren"));
  lv_obj_align(pinTitle, LV_ALIGN_TOP_MID, 0, 18);
  pinStatus = makeLabel(scrPin, &font_18);
  lv_obj_set_width(pinStatus, 432);
  lv_obj_set_style_text_align(pinStatus, LV_TEXT_ALIGN_CENTER, 0);
  lv_label_set_text(pinStatus, page == PinPage::Enroll ? tr("Vergessen? Nur USB-Reset löscht die PIN.") :
                                   page == PinPage::Disable ? tr("PIN erneut eingeben, um die Sperre zu entfernen.") :
                                                                tr("6–10 Zeichen: 0–9, * und #"));
  lv_obj_align(pinStatus, LV_ALIGN_TOP_MID, 0, 57);
  pinMask = makeLabel(scrPin, &font_26);
  lv_obj_align(pinMask, LV_ALIGN_TOP_MID, 0, 110);
  for (int i = 0; i < 12; ++i) {
    const char key = "123456789*0#"[i];
    const char text[] = {key, '\0'};
    addPinKey(text, key, 24 + i % 3 * 146, 155 + i / 3 * 61, 140, 55);
  }
  addPinKey(tr("Abbrechen"), 0, 24, 408, 140, 55);
  addPinKey(tr("Löschen"), -2, 170, 408, 140, 55);
  pinSubmit = addPinKey(page == PinPage::Disable ? tr("Ausschalten") : "OK", -1, 316, 408, 140, 55);
  lv_screen_load(scrPin);
}

static bool co2Shown(const UiView& v) {
  return v.co2Button && v.state.valid && v.state.co2Limit.supported && v.wifiConnected &&
         !v.stale && !v.solar && !v.loadManagement && !v.readOnly;
}

static bool canEditCo2(const UiView& v) {
  return co2Shown(v) && v.pendingMode == ChargeMode::None && !v.pendingCo2;
}

static bool priceShown(const UiView& v) {
  return v.priceButton && v.state.valid && v.state.priceLimit.supported && v.wifiConnected && !v.stale && !v.solar &&
         !v.loadManagement && !v.readOnly;
}

static bool canEditPrice(const UiView& v) {
  return priceShown(v) && v.pendingMode == ChargeMode::None && !v.pendingPrice;
}

static bool planShown(const UiView& v) {
  return v.planButton && v.now && v.state.valid && v.state.plan.supported && v.wifiConnected && !v.stale && !v.solar &&
         !v.loadManagement && !v.readOnly;
}

static bool canEditPlan(const UiView& v) {
  return planShown(v) && v.pendingMode == ChargeMode::None && !v.pendingVehicle && !v.pendingPlan;
}

// Der Entwurf gilt nur, solange evcc denselben Plan für dasselbe Fahrzeug meldet
static bool currentPlanPicker(const UiView& v) {
  return canEditPlan(v) && v.loadpoint == planLoadpoint && chargeplan::same(v.state.plan, planBefore) &&
         !strcmp(v.state.vehicleName, planVehicle);
}

static bool phasesShown(const UiView& v) {
  return phasesCb && v.phasesButton && v.state.valid && phases::valid(v.state.phaseSelection.configured) &&
         v.wifiConnected && !v.stale && !v.solar && !v.loadManagement && !v.readOnly;
}

static bool chargingSettingsShown(const UiView& v) { return co2Shown(v) || priceShown(v) || phasesShown(v) || planShown(v); }

static bool canEditPhases(const UiView& v) {
  return phasesShown(v) && v.pendingMode == ChargeMode::None && !v.pendingPhases;
}

static bool currentPhasePicker(const UiView& v) {
  return canEditPhases(v) && v.loadpoint == phaseLoadpoint && phases::matches(v.state.phaseSelection, phaseBefore);
}

static bool canOpenLimit(const UiView& v) {
  return limitShown(v) && !v.stale && !v.solar && !v.loadManagement;
}

static void openPicker(Picker page) {
  if (!hasLastView || lastView.overview) return;
  if (page == Picker::Charging && !chargingSettingsShown(lastView)) return;
  if (page == Picker::Co2 && !canEditCo2(lastView)) return;
  if (page == Picker::Price && !canEditPrice(lastView)) return;
  if (page == Picker::Phases && !canEditPhases(lastView)) return;
  if (page == Picker::Plan && !canEditPlan(lastView)) return;
  if (page == Picker::Limit && !canOpenLimit(lastView)) return;
  pickFromCharging = pickPage == Picker::Charging && page != Picker::Charging;
  pickPage = page;
  closeAsk();
  modePress.active = false;
  pickerEnergy = !lastView.state.socBased;
  if (page == Picker::Co2) {
    co2Before = lastView.state.co2Limit.value;
    co2Draft = co2Before == co2::UNSET ? 0 : (int)lround(co2Before);
    co2Edited = false;
  } else if (page == Picker::Price) {
    priceBefore = lastView.state.priceLimit;
    priceDraft = pricelimit::toMilli(priceBefore);
    priceEdited = false;
  } else if (page == Picker::Plan) {
    const UiView& v = lastView;
    planBefore = planDraft = v.state.plan;
    planLoadpoint = v.loadpoint;
    snprintf(planVehicle, sizeof(planVehicle), "%s", v.state.vehicleName);
    planNone = false;
    if (!planBefore.time)
      planDraft = {true, planBefore.soc, chargeplan::next(v.now, v.planMinute, timezones::offsetSeconds),
                   (float)(planBefore.soc ? v.planSoc : v.planEnergy)};
  } else if (page == Picker::Phases) {
    phaseBefore = lastView.state.phaseSelection.configured;
    phaseLoadpoint = lastView.loadpoint;
  }
  renderPicker();
  lv_obj_remove_flag(picker, LV_OBJ_FLAG_HIDDEN);
  deco::setCovered(true);
  lv_timer_reset(pickTimer);
  lv_timer_resume(pickTimer);
}

static void onLimitClicked(lv_event_t*) {
  if (allowTouchChange()) openPicker(chargingSettingsShown(lastView) ? Picker::Charging : Picker::Limit);
}

static void onPickCancel(lv_event_t*) {
  if (pickFromCharging && chargingSettingsShown(lastView)) openPicker(Picker::Charging);
  else closePicker();
}

static bool priceSubunit() { return gridprice::subunit(lastView.state.gridPrice.currency); }

static void onPick(lv_event_t* e) {
  if (!allowTouchChange()) return;
  const int i = (int)(intptr_t)lv_event_get_user_data(e);
  if (pickPage == Picker::Charging) {
    if (i == 0) openPicker(Picker::Limit);
    if (i == 1) openPicker(priceShown(lastView) ? Picker::Price : Picker::Co2);
    if (i == 2) openPicker(Picker::Phases);
    if (i == 3) openPicker(Picker::Plan);
    return;
  }
  if (pickPage == Picker::Phases) {
    if (!currentPhasePicker(lastView)) return closePicker();
    if (i >= 0 && i < 3 && phases::canChange(lastView.state.phaseSelection, phaseBefore, PHASE_OPTIONS[i])) {
      closePicker();
      phasesCb(phaseLoadpoint, phaseBefore, PHASE_OPTIONS[i]);
    }
    return;
  }
  if (pickPage == Picker::Co2) {
    if (!canEditCo2(lastView) || lastView.state.co2Limit.value != co2Before) return closePicker();
    if (i == CO2_SAVE) {
      closePicker();
      if (co2Cb && co2Edited && co2Draft != co2Before) co2Cb(co2Before, co2Draft);
    } else if (i >= 0 && i < CO2_SAVE) {
      co2Draft = LV_MAX(0, LV_MIN(co2::MAX_VALUE, co2Draft + CO2_STEPS[i]));
      co2Edited = true;
      lv_timer_reset(pickTimer);
      renderPicker();
    }
    return;
  }
  if (pickPage == Picker::Price) {
    if (!canEditPrice(lastView) || !pricelimit::same(lastView.state.priceLimit, priceBefore)) return closePicker();
    if (i == PRICE_SAVE) {
      closePicker();
      if (priceCb && priceEdited && !pricelimit::confirmed(priceBefore, priceDraft)) priceCb(priceBefore, priceDraft);
    } else if (i >= 0 && i <= PRICE_NONE) {
      priceDraft = i == PRICE_NONE ? pricelimit::NONE
                                   : pricelimit::add(priceDraft, pricelimit::step(i, priceSubunit()));
      priceEdited = true;
      lv_timer_reset(pickTimer);
      renderPicker();
    }
    return;
  }
  if (pickPage == Picker::Plan) {
    if (!currentPlanPicker(lastView)) return closePicker();
    if (i == PLAN_SAVE) {
      const chargeplan::Plan target = planNone ? chargeplan::Plan(true, planBefore.soc) : planDraft;
      closePicker();
      if (planCb && !chargeplan::same(planBefore, target)) planCb(planBefore, target);
      return;
    }
    planNone = i == PLAN_NONE;
    if (i >= 0 && i < 4) planDraft.time = chargeplan::shift(planDraft.time, PLAN_MINUTES[i], lastView.now);
    else if (i >= 4 && i < PLAN_NONE)
      planDraft.goal = chargeplan::adjust(planDraft.goal, (planDraft.soc ? PLAN_SOC : PLAN_ENERGY)[i - 4], planDraft.soc);
    lv_timer_reset(pickTimer);
    renderPicker();
    return;
  }
  if (pickPage != Picker::Limit || !canOpenLimit(lastView)) return;
  const bool energy = pickerEnergy;
  closePicker();
  if (limitCb && !lastView.readOnly) limitCb(energy, (energy ? PICK_ENERGY : PICK_SOC)[i]);
}

// Fahrzeugzeile: so breit wie ihr Text, damit die Hülle beim Antippen genau ihn umschließt.
// Nur ein zu langer Text bekommt die volle Breite und wird mit "…" gekürzt – mit fester
// Kürzung und Breite nach Inhalt zusammen bliebe vom Text nur "…" übrig.
static void setVehicleText(const char* text, int reserved = 0) {
  const int MAX_W = CONTENT_W - 24 - reserved;
  lv_point_t size;
  lv_text_get_size(&size, text, &font_22, 0, 0, LV_COORD_MAX, LV_TEXT_FLAG_NONE);
  const bool tooLong = size.x > MAX_W;
  lv_label_set_long_mode(lblVehicle, tooLong ? LV_LABEL_LONG_DOT : LV_LABEL_LONG_CLIP);
  lv_obj_set_width(lblVehicle, tooLong ? MAX_W : LV_SIZE_CONTENT);
  lv_label_set_text(lblVehicle, text);
}

static void drawRect(lv_layer_t* layer, int x, int y, int w, int h, int radius, lv_color_t color) {
  lv_draw_rect_dsc_t dsc;
  lv_draw_rect_dsc_init(&dsc);
  dsc.radius = radius;
  dsc.bg_color = color;
  dsc.bg_opa = LV_OPA_COVER;
  const lv_area_t area = {x, y, x + w - 1, y + h - 1};
  lv_draw_rect(layer, &dsc, &area);
}

// text muss bis zum Ende des Zeichnens bestehen bleiben (steht in chartModel bzw. plantModel)
static void drawText(lv_layer_t* layer, const char* text, const lv_font_t* font, lv_color_t color, int x, int y,
                     int w, lv_text_align_t align) {
  lv_draw_label_dsc_t dsc;
  lv_draw_label_dsc_init(&dsc);
  dsc.font = font;
  dsc.color = color;
  dsc.text = text;
  dsc.align = align;
  const lv_area_t area = {x, y, x + w - 1, y + font->line_height - 1};
  lv_draw_label(layer, &dsc, &area);
}

static void onChartDraw(lv_event_t* e) {
  const Theme& t = *theme;
  lv_layer_t* layer = lv_event_get_layer(e);
  lv_area_t c;
  lv_obj_get_content_coords((lv_obj_t*)lv_event_get_target(e), &c);
  const int base = c.y1 + CHART_H;
  for (int i = 0; i < chartModel.count; i++) {
    const ChartBar& bar = chartModel.bar[i];
    drawRect(layer, c.x1 + bar.x, base - bar.height, chartModel.width, bar.height, 6, bar.solid ? t.solar : t.border);
    if (bar.filled) drawRect(layer, c.x1 + bar.x, base - bar.filled, chartModel.width, bar.filled, 6, t.solar);
  }
  // Saisonale Deko: Stern auf dem höchsten Balken (bei gleich hohen auf dem ersten)
  if (deco::enabled() && chartModel.count > 0) {
    int peak = 0;
    for (int i = 1; i < chartModel.count; i++)
      if (chartModel.bar[i].height > chartModel.bar[peak].height) peak = i;
    const ChartBar& bar = chartModel.bar[peak];
    deco::drawStar(layer, c.x1 + bar.x + chartModel.width / 2, base - bar.height - 4);
  }
  for (int i = 0; i < chartModel.axisCount; i++)
    drawText(layer, chartModel.axisText[i], &font_16, t.muted, c.x1 + chartModel.axisX[i] - 20, base + 5, 40,
             LV_TEXT_ALIGN_CENTER);
}

static void onPlantsDraw(lv_event_t* e) {
  const Theme& t = *theme;
  lv_layer_t* layer = lv_event_get_layer(e);
  lv_area_t c;
  lv_obj_get_content_coords((lv_obj_t*)lv_event_get_target(e), &c);
  // Name und der größere Wert auf gemeinsamer Grundlinie
  const int nameY = (font_24.line_height - font_24.base_line) - (font_22.line_height - font_22.base_line);
  for (int i = 0; i < plantModel.count; i++) {
    const int y = c.y1 + i * (plantRowH() + PLANT_GAP);
    drawText(layer, plantModel.name[i], &font_22, t.text, c.x1, y + nameY, CONTENT_W, LV_TEXT_ALIGN_LEFT);
    drawText(layer, plantModel.value[i], &font_24, t.text, c.x1, y, CONTENT_W, LV_TEXT_ALIGN_RIGHT);
    const int trackY = y + font_24.line_height + 5;
    drawRect(layer, c.x1, trackY, CONTENT_W, PLANT_TRACK_H, PLANT_TRACK_H / 2, t.border);
    if (plantModel.filled[i]) drawRect(layer, c.x1, trackY, plantModel.filled[i], PLANT_TRACK_H, PLANT_TRACK_H / 2, t.solar);
  }
}

static void onCircuitsDraw(lv_event_t* e) {
  const Theme& t = *theme;
  lv_layer_t* layer = lv_event_get_layer(e);
  lv_area_t c;
  lv_obj_get_content_coords((lv_obj_t*)lv_event_get_target(e), &c);
  const int labelW = circuitModel.actualWidth + circuitModel.separatorWidth + circuitModel.maximumWidth +
                     circuitModel.unitGap + circuitModel.unitWidth;
  for (int i = 0; i < circuitModel.count; i++) {
    const CircuitRow& row = circuitModel.rows[i];
    const int y = c.y1 + i * (circuitModel.rowHeight + CIRCUIT_ROW_GAP);
    const int indent = row.depth * CIRCUIT_INDENT;
    if (row.depth) {
      lv_draw_line_dsc_t line;
      lv_draw_line_dsc_init(&line);
      line.color = t.muted;
      line.width = 2;
      line.round_start = line.round_end = 1;
      line.p1 = {c.x1 + indent - 15, y + 4};
      line.p2 = {c.x1 + indent - 15, y + 13};
      lv_draw_line(layer, &line);
      line.p1 = line.p2;
      line.p2 = {c.x1 + indent - 5, y + 13};
      lv_draw_line(layer, &line);
      line.p1 = {c.x1 + indent - 9, y + 9};
      lv_draw_line(layer, &line);
      line.p1 = {c.x1 + indent - 9, y + 17};
      lv_draw_line(layer, &line);
    }
    drawText(layer, row.name, &font_18, circuitModel.live ? t.text : t.muted, c.x1 + indent, y, CONTENT_W - indent,
             LV_TEXT_ALIGN_LEFT);
    if (row.overflow) continue;
    const int trackW = CONTENT_W - indent - labelW - CIRCUIT_RIGHT_PAD - 8;
    for (int part = 0; part < 2; ++part) {
      const int trackY = y + font_18.line_height + part * (CIRCUIT_TRACK_H + 3);
      drawRect(layer, c.x1 + indent, trackY, trackW, CIRCUIT_TRACK_H, CIRCUIT_TRACK_H / 2, t.border);
      const circuit::LoadState state = circuit::loadState(row.ratio[part]);
      if (state != circuit::LoadState::Unavailable) {
        const int filled = (int)lroundf(constrain(row.ratio[part], 0.0f, 1.0f) * trackW);
        const lv_color_t color = !circuitModel.live ? t.muted
                                 : state == circuit::LoadState::Exceeded ? t.error
                                 : state == circuit::LoadState::Warning ? t.warn : t.solar;
        if (filled) drawRect(layer, c.x1 + indent, trackY, filled, CIRCUIT_TRACK_H, CIRCUIT_TRACK_H / 2, color);
      }
      const lv_color_t color = !circuitModel.live ? t.muted
                               : state == circuit::LoadState::Exceeded ? t.error
                               : state == circuit::LoadState::Warning ? t.warn : t.text;
      int x = c.x1 + CONTENT_W - labelW - CIRCUIT_RIGHT_PAD;
      drawText(layer, row.actual[part], &font_16, color, x, trackY, circuitModel.actualWidth, LV_TEXT_ALIGN_RIGHT);
      x += circuitModel.actualWidth;
      drawText(layer, "/", &font_16, color, x, trackY, circuitModel.separatorWidth, LV_TEXT_ALIGN_CENTER);
      x += circuitModel.separatorWidth;
      drawText(layer, row.maximum[part], &font_16, color, x, trackY, circuitModel.maximumWidth, LV_TEXT_ALIGN_RIGHT);
      x += circuitModel.maximumWidth + circuitModel.unitGap;
      drawText(layer, part == 0 ? "A" : "kW", &font_16, color, x, trackY, circuitModel.unitWidth,
               LV_TEXT_ALIGN_LEFT);
    }
  }
}

static void centerVehicleRow(lv_event_t*) {
  if (lv_obj_has_flag(rowVehicle, LV_OBJ_FLAG_HIDDEN)) return;
  // Die reine Solar-Beschriftung darf den freien Rand der Kopfzeile nutzen;
  // Fahrzeug- und Ladelimit-Tasten bleiben vollständig unter der Kopfzeile.
  const bool solar = lastView.solar;
  const int titleBottom = lv_obj_get_y2(lblTitle) - HEADER_H;
  const int minY = solar ? titleBottom + 1 : 0;
  auto* below = lv_obj_has_flag(contPower, LV_OBJ_FLAG_HIDDEN) ? contIdle : contPower;
  const int targetY = LV_MAX(minY, (titleBottom + lv_obj_get_y(below) - lv_obj_get_height(rowVehicle)) / 2);
  const int delta = targetY - lv_obj_get_y(rowVehicle);
  if (delta) lv_obj_set_style_translate_y(rowVehicle, lv_obj_get_style_translate_y(rowVehicle, 0) + delta, 0);
}

// Ladeleistung in Rentierstärken: nur mit Deko, beim Laden und kurz nach dem Antippen
static bool rsShown(const UiView& v) {
  const EvccState& s = v.state;
  return rsActive && lv_tick_elaps(rsStart) < RS_MS && deco::enabled() && !v.solar && !v.loadManagement &&
         s.valid && !v.stale &&
         s.connected && s.charging && !s.heating;
}

static void onPowerClicked(lv_event_t*) {
  if (!hasLastView) return;
  rsActive = true;
  rsStart = lv_tick_get();
  if (!rsShown(lastView)) {
    rsActive = false;
    return;
  }
  lv_timer_reset(rsTimer);
  lv_timer_resume(rsTimer);
  ui::render(lastView);
}

static void onRsEnd(lv_timer_t* timer) {
  lv_timer_pause(timer);
  rsActive = false;
  if (hasLastView) ui::render(lastView);
}

// Bahn des Rentierschlittens: mittig zwischen Fahrzeugzeile und Oberkante der Ziffern
static int sleighLane() {
  lv_obj_update_layout(scrMain);
  lv_area_t a;
  int top = HEADER_H;
  if (!lv_obj_has_flag(rowVehicle, LV_OBJ_FLAG_HIDDEN)) {
    lv_obj_get_coords(rowVehicle, &a);
    top = a.y2 + 1;
  }
  lv_obj_get_content_coords(lblPower, &a);
  int digits = a.y1;
  lv_font_glyph_dsc_t g;
  if (lv_font_get_glyph_dsc(&font_big, &g, '0', 0)) digits += font_big.line_height - font_big.base_line - g.box_h - g.ofs_y;
  return (top + digits) / 2;
}

static void buildMain() {
  scrMain = lv_obj_create(nullptr);
  lv_obj_remove_flag(scrMain, LV_OBJ_FLAG_SCROLLABLE);
  lv_obj_add_event_cb(scrMain, [](lv_event_t*) { closeFirmwareInfo(); }, LV_EVENT_SCREEN_UNLOAD_START, nullptr);
  // Saisonale Deko: Schnee und Schlitten liegen hinter allem
  deco::createBack(scrMain);

  // Kopfzeile (Titel lange drücken → Einstellungen)
  header = makeBox(scrMain);
  lv_obj_set_size(header, HEADER_MIN_W, HEADER_H);
  lv_obj_add_flag(header, LV_OBJ_FLAG_CLICKABLE);
  lv_obj_add_event_cb(header, onHeaderLongPress, LV_EVENT_LONG_PRESSED, nullptr);
  lv_obj_add_event_cb(header, onHeaderShortClick, LV_EVENT_SHORT_CLICKED, nullptr);
  lblTitle = makeLabel(header, TITLE_FONT);
  lv_obj_align(lblTitle, LV_ALIGN_LEFT_MID, MARGIN + 4, 4);

  static lv_font_t headerFont = font_26;
  headerFont.get_glyph_dsc = headerGlyph;
  lblClock = makeLabel(scrMain, &headerFont);
  lv_obj_align(lblClock, LV_ALIGN_TOP_RIGHT, -MARGIN - 4, 0);
  lv_obj_set_style_pad_top(lblClock, (HEADER_H - font_26.line_height) / 2 + 4, 0);
  lblIcons = makeLabel(scrMain, &font_26);
  // Ladestand des Hausakkus – gehört zum Haus, bleibt beim Wischen stehen.
  // Mit Battery Boost (Einstellung) wird daraus im Modus Smart ein Knopf.
  btnBattery = makeBox(scrMain);
  lv_obj_set_size(btnBattery, LV_SIZE_CONTENT, LV_SIZE_CONTENT);
  lv_obj_set_style_radius(btnBattery, LV_RADIUS_CIRCLE, 0);
  lv_obj_set_ext_click_area(btnBattery, 16);
  lv_obj_add_event_cb(btnBattery, onBatteryClicked, LV_EVENT_CLICKED, nullptr);
  lblBattery = makeLabel(btnBattery, &headerFont);

  // Mittelteil: Inhalt vertikal zentriert zwischen Kopfzeile und Modusumschalter,
  // ausgeblendete Elemente nehmen keinen Platz ein
  lv_obj_add_event_cb(scrMain, onGesture, LV_EVENT_GESTURE, nullptr);

  overviewBody = makeBox(scrMain);
  lv_obj_set_size(overviewBody, 480, 480 - HEADER_H);
  lv_obj_set_pos(overviewBody, 0, HEADER_H);
  lv_obj_remove_flag(overviewBody, LV_OBJ_FLAG_CLICKABLE);
  lv_obj_add_flag(overviewBody, LV_OBJ_FLAG_HIDDEN);

  mid = makeBox(scrMain);
  lv_obj_set_pos(mid, 0, HEADER_H);
  lv_obj_set_size(mid, 480, SEG_Y - HEADER_H);
  lv_obj_set_flex_flow(mid, LV_FLEX_FLOW_COLUMN);
  lv_obj_set_flex_align(mid, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);

  // Kleine Zeile über der großen Zahl: Fahrzeug mit Ladestand bzw. "Kein Fahrzeug" über dem Überschuss.
  // Sind in evcc Fahrzeuge angelegt, lässt sich das Fahrzeug hier per Antippen wechseln.
  rowVehicle = makeBox(mid);
  lv_obj_set_size(rowVehicle, LV_SIZE_CONTENT, LV_SIZE_CONTENT);
  lv_obj_set_flex_flow(rowVehicle, LV_FLEX_FLOW_ROW);
  lv_obj_set_flex_align(rowVehicle, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
  lv_obj_set_style_pad_column(rowVehicle, LIMIT_GAP, 0);
  lv_obj_set_style_margin_bottom(rowVehicle, 2, 0);
  btnVehicle = makeBox(rowVehicle);
  lv_obj_set_size(btnVehicle, LV_SIZE_CONTENT, LV_SIZE_CONTENT);
  lv_obj_set_style_radius(btnVehicle, LV_RADIUS_CIRCLE, 0);
  lv_obj_set_style_pad_hor(btnVehicle, 12, 0);
  lv_obj_set_style_pad_ver(btnVehicle, 2, 0);
  lv_obj_set_ext_click_area(btnVehicle, 12);
  lv_obj_add_event_cb(btnVehicle, onVehicleClicked, LV_EVENT_CLICKED, nullptr);
  lblVehicle = makeLabel(btnVehicle, &font_22);
  lv_obj_set_style_text_align(lblVehicle, LV_TEXT_ALIGN_CENTER, 0);
  // Ladelimit als eigene Fläche daneben (Einstellung): mit Rahmen, damit sie als Taste erkennbar ist
  btnLimit = makeBox(rowVehicle);
  lv_obj_set_size(btnLimit, LV_SIZE_CONTENT, LV_SIZE_CONTENT);
  lv_obj_set_style_radius(btnLimit, LV_RADIUS_CIRCLE, 0);
  lv_obj_set_style_pad_hor(btnLimit, LIMIT_PAD, 0);
  lv_obj_set_style_pad_ver(btnLimit, 2, 0);
  lv_obj_set_style_border_width(btnLimit, 1, 0);
  lv_obj_set_style_bg_opa(btnLimit, LV_OPA_COVER, 0);
  lv_obj_set_ext_click_area(btnLimit, 12);
  lv_obj_add_flag(btnLimit, LV_OBJ_FLAG_CLICKABLE);
  lv_obj_add_event_cb(btnLimit, onLimitClicked, LV_EVENT_CLICKED, nullptr);
  lblLimit = makeLabel(btnLimit, &font_22);

  // Ladeleistung – Zahl und Einheit auf gemeinsamer Grundlinie
  contPower = makeBox(mid);
  lv_obj_set_size(contPower, LV_SIZE_CONTENT, LV_SIZE_CONTENT);
  lv_obj_set_flex_flow(contPower, LV_FLEX_FLOW_ROW);
  lv_obj_set_flex_align(contPower, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_END, LV_FLEX_ALIGN_END);
  lv_obj_set_style_pad_column(contPower, 12, 0);
  // Die Mütze der Deko ragt über das Symbol hinaus; Antippen zeigt mit Deko Rentierstärken
  lv_obj_add_flag(contPower, LV_OBJ_FLAG_OVERFLOW_VISIBLE);
  lv_obj_add_event_cb(contPower, onPowerClicked, LV_EVENT_CLICKED, nullptr);
  lblPower = makeLabel(contPower, &font_big);
  lblUnit = makeLabel(contPower, &font_32);
  lv_label_set_text(lblUnit, "kW");
  lv_obj_set_style_pad_bottom(lblUnit, font_big.base_line - font_32.base_line, 0);
  // Grüner Blitz wie in evcc, solange geladen wird; unsichtbar statt ausgeblendet, damit die Zahl nicht springt
  lblBolt = makeLabel(contPower, &font_icon_big);
  setBigIcon(ICON_BOLT);

  // Anzeige ohne Fahrzeug / ohne Daten
  contIdle = makeBox(mid);
  lv_obj_set_size(contIdle, LV_SIZE_CONTENT, LV_SIZE_CONTENT);
  lv_obj_set_flex_flow(contIdle, LV_FLEX_FLOW_ROW);
  lv_obj_set_flex_align(contIdle, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
  lv_obj_set_style_pad_column(contIdle, 20, 0);
  lblIdleIcon = makeLabel(contIdle, &font_icon_big);
  lblIdleText = makeLabel(contIdle, &font_32);

  // Statuszeile
  lblStatus = makeLabel(mid, &font_22);
  lv_obj_set_width(lblStatus, CONTENT_W);
  lv_label_set_long_mode(lblStatus, LV_LABEL_LONG_DOT);
  lv_obj_set_style_text_align(lblStatus, LV_TEXT_ALIGN_CENTER, 0);
  lv_obj_set_style_pad_top(lblStatus, 4, 0);

  // Energiebalken wie in evcc: woher der Strom gerade kommt und was ins Netz geht
  barBlock = makeBox(mid);
  lv_obj_set_size(barBlock, CONTENT_W, LV_SIZE_CONTENT);
  lv_obj_set_style_pad_top(barBlock, 12, 0);
  barBg = makeBox(barBlock);
  lv_obj_set_size(barBg, CONTENT_W, BAR_H);
  lv_obj_set_style_radius(barBg, BAR_H / 2, 0);
  lv_obj_set_style_clip_corner(barBg, true, 0);
  for (int i = 0; i < FLOW_COUNT; i++) {
    flowPart[i] = makeBox(barBg);
    lv_obj_set_height(flowPart[i], BAR_H);
    lv_obj_set_style_bg_opa(flowPart[i], LV_OPA_COVER, 0);
    flowLbl[i] = makeLabel(flowPart[i], &font_22);
    lv_obj_center(flowLbl[i]);
  }

  // Solarseite: Erzeugung je Stunde – erzeugt (grün) und Prognose (grau)
  chartBlock = makeBox(mid);
  lv_obj_set_size(chartBlock, CONTENT_W, 14 + CHART_H + 5 + font_16.line_height);
  lv_obj_set_style_pad_top(chartBlock, 14, 0);
  lv_obj_add_event_cb(chartBlock, onChartDraw, LV_EVENT_DRAW_MAIN, nullptr);

  // Solarseite bei mehreren Anlagen: Leistung je Anlage mit Balken im Verhältnis zur stärksten
  plantsBlock = makeBox(mid);
  lv_obj_set_width(plantsBlock, CONTENT_W);
  lv_obj_set_style_pad_top(plantsBlock, 16, 0);
  lv_obj_add_event_cb(plantsBlock, onPlantsDraw, LV_EVENT_DRAW_MAIN, nullptr);

  circuitsViewport = makeBox(mid);
  lv_obj_set_width(circuitsViewport, CONTENT_W);
  lv_obj_add_flag(circuitsViewport, LV_OBJ_FLAG_SCROLLABLE);
  lv_obj_set_scroll_dir(circuitsViewport, LV_DIR_VER);
  lv_obj_set_scrollbar_mode(circuitsViewport, LV_SCROLLBAR_MODE_AUTO);
  lv_obj_set_style_bg_color(circuitsViewport, theme->muted, LV_PART_SCROLLBAR);
  lv_obj_set_style_bg_opa(circuitsViewport, LV_OPA_50, LV_PART_SCROLLBAR);
  lv_obj_set_style_width(circuitsViewport, 4, LV_PART_SCROLLBAR);
  lv_obj_set_style_radius(circuitsViewport, LV_RADIUS_CIRCLE, LV_PART_SCROLLBAR);
  circuitsBlock = makeBox(circuitsViewport);
  lv_obj_remove_flag(circuitsBlock, LV_OBJ_FLAG_CLICKABLE);
  lv_obj_set_width(circuitsBlock, CONTENT_W);
  lv_obj_add_event_cb(circuitsBlock, onCircuitsDraw, LV_EVENT_DRAW_MAIN, nullptr);

  // Kacheln mit den Werten der Ladesitzung bzw. ohne Fahrzeug Sonne, Haus und Akku
  tiles = makeBox(mid);
  lv_obj_set_size(tiles, CONTENT_W, LV_SIZE_CONTENT);
  lv_obj_set_style_pad_top(tiles, 10, 0);
  lv_obj_set_style_pad_column(tiles, TILE_GAP, 0);
  lv_obj_set_flex_flow(tiles, LV_FLEX_FLOW_ROW);
  for (int i = 0; i < 3; i++) {
    tile[i] = makeBox(tiles);
    lv_obj_set_height(tile[i], TILE_H);
    lv_obj_set_flex_grow(tile[i], 1);
    lv_obj_set_style_radius(tile[i], 16, 0);
    lv_obj_set_style_bg_opa(tile[i], LV_OPA_COVER, 0);
    lv_obj_set_style_pad_left(tile[i], 14, 0);
    tileLabel[i] = makeLabel(tile[i], &font_18);
    lv_obj_set_pos(tileLabel[i], 0, 7);
    tileValue[i] = makeLabel(tile[i], &font_24);
    lv_obj_set_pos(tileValue[i], 0, 29);
  }

  // Modusumschalter wie in evcc: Pill-Gruppe, aktiver Modus gefüllt
  segBg = makeBox(scrMain);
  lv_obj_set_pos(segBg, MARGIN, SEG_Y);
  lv_obj_set_size(segBg, CONTENT_W, SEG_H);
  lv_obj_set_style_radius(segBg, SEG_H / 2, 0);
  lv_obj_set_style_bg_opa(segBg, LV_OPA_COVER, 0);
  lv_obj_set_style_border_width(segBg, 1, 0);
  lv_obj_set_style_pad_all(segBg, 6, 0);
  lv_obj_set_style_pad_column(segBg, 6, 0);
  lv_obj_set_flex_flow(segBg, LV_FLEX_FLOW_ROW);
  for (int i = 0; i < 3; i++) {
    seg[i] = makeBox(segBg);
    // Beim Ziehen nicht auf einer anderen Modustaste neu anfangen.
    lv_obj_add_flag(seg[i], LV_OBJ_FLAG_CLICKABLE);
    lv_obj_add_flag(seg[i], LV_OBJ_FLAG_PRESS_LOCK);
    lv_obj_set_height(seg[i], LV_PCT(100));
    lv_obj_set_style_radius(seg[i], SEG_H / 2 - 6, 0);
    lv_obj_set_style_bg_opa(seg[i], LV_OPA_COVER, LV_STATE_PRESSED);
    lv_obj_add_event_cb(seg[i], onSegment, LV_EVENT_ALL, (void*)(intptr_t)i);
    lv_obj_t* col = makeBox(seg[i]);
    lv_obj_remove_flag(col, LV_OBJ_FLAG_CLICKABLE);  // Klicks gehen an die Taste
    lv_obj_set_size(col, LV_SIZE_CONTENT, LV_SIZE_CONTENT);
    lv_obj_set_flex_flow(col, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_flex_align(col, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_center(col);
    segLbl[i] = makeLabel(col, &font_24);
    lv_label_set_text(segLbl[i], tr(SEG_TEXT[i]));
    segSub[i] = makeLabel(col, &font_16);
    lv_label_set_text(segSub[i], tr(SEG_SUB[i]));
  }

  // Breite nach Textlänge statt gleicher Drittel: jede Taste bekommt ihren Text plus gleich viel Rand,
  // damit auch "Langsam" und "volle Leistung" in der gefüllten Taste nicht an den Rand stoßen
  int textW[3], sum = 0;
  for (int i = 0; i < 3; i++) {
    lv_point_t a, b;
    lv_text_get_size(&a, tr(SEG_TEXT[i]), &font_24, 0, 0, LV_COORD_MAX, LV_TEXT_FLAG_NONE);
    lv_text_get_size(&b, tr(SEG_SUB[i]), &font_16, 0, 0, LV_COORD_MAX, LV_TEXT_FLAG_NONE);
    textW[i] = LV_MAX(a.x, b.x);
    sum += textW[i];
  }
  const int inner = CONTENT_W - 2 * 6 - 2 * 6 - 2;  // Innenabstand, Lücken, Rahmen
  const int extra = (inner - sum) / 3;
  for (int i = 0; i < 3; i++) lv_obj_set_width(seg[i], textW[i] + extra);

  // Hinweis oberhalb der unveränderten Modustasten, ohne eigene Trefferfläche.
  lblStopHint = makeLabel(scrMain, &font_16);
  lv_label_set_text(lblStopHint, tr("Zum Stoppen 3 s halten"));
  lv_obj_remove_flag(lblStopHint, LV_OBJ_FLAG_CLICKABLE);

  // Punkte unter dem Modusumschalter, nur bei mehreren Ladepunkten
  dots = makeBox(scrMain);
  lv_obj_set_size(dots, LV_SIZE_CONTENT, DOT);
  lv_obj_align(dots, LV_ALIGN_BOTTOM_MID, 0, -DOTS_BOTTOM);
  lv_obj_set_flex_flow(dots, LV_FLEX_FLOW_ROW);
  lv_obj_set_style_pad_column(dots, 12, 0);
  for (int i = 0; i < MAX_DISPLAY_PAGES; i++) {
    dot[i] = makeBox(dots);
    lv_obj_set_size(dot[i], DOT, DOT);
    lv_obj_set_style_radius(dot[i], LV_RADIUS_CIRCLE, 0);
    lv_obj_set_style_bg_opa(dot[i], LV_OPA_COVER, 0);
  }
  lv_obj_add_event_cb(mid, centerVehicleRow, LV_EVENT_LAYOUT_CHANGED, nullptr);

  // Lichterkette über den Inhalten; die Auswahl des Ladelimits (buildPicker) liegt darüber
  deco::createFront(scrMain);
  for (lv_obj_t* o : {lblTitle, lblClock, lblIcons, btnBattery, lblVehicle, lblPower, lblUnit, lblBolt, lblIdleIcon,
                      lblIdleText, lblStatus, chartBlock, plantsBlock, dots, lblStopHint})
    deco::avoid(o);
  deco::cover(barBg);
  deco::cover(btnLimit);
  for (lv_obj_t* o : tile) deco::cover(o, deco::Cap::Tile);
  deco::cover(segBg, deco::Cap::Pill);
  deco::hat(lblBolt);
  deco::extend(chartBlock, STAR_EXT);
  rsTimer = lv_timer_create(onRsEnd, RS_MS, nullptr);
  lv_timer_pause(rsTimer);
}

static void buildPicker() {
  picker = makeBox(scrMain);
  lv_obj_set_size(picker, 480, 480);
  lv_obj_set_style_bg_opa(picker, LV_OPA_COVER, 0);
  lv_obj_add_flag(picker, LV_OBJ_FLAG_CLICKABLE);         // fängt Berührungen ab
  lv_obj_remove_flag(picker, LV_OBJ_FLAG_GESTURE_BUBBLE);  // kein Wischen zum nächsten Ladepunkt
  lv_obj_add_flag(picker, LV_OBJ_FLAG_HIDDEN);

  lblPickTitle = makeLabel(picker, &font_26);
  lv_label_set_text(lblPickTitle, tr("Ladelimit"));
  lv_obj_set_pos(lblPickTitle, MARGIN + 4, (HEADER_H - font_26.line_height) / 2 + 4);
  lblPickSub = makeLabel(picker, &font_22);
  lv_obj_set_width(lblPickSub, CONTENT_W - 8);
  lv_label_set_long_mode(lblPickSub, LV_LABEL_LONG_DOT);
  lv_obj_set_pos(lblPickSub, MARGIN + 4, HEADER_H + 4);
  lblPickLimitInfo = makeLabel(picker, &font_22);
  lv_obj_set_pos(lblPickLimitInfo, MARGIN + 4, HEADER_H + 4 + font_22.line_height + 6);
  lv_obj_add_flag(lblPickLimitInfo, LV_OBJ_FLAG_HIDDEN);

  for (int i = 0; i < PICK_MAX; i++) {
    pickBtn[i] = makeBox(picker);
    lv_obj_set_style_radius(pickBtn[i], 20, 0);
    lv_obj_set_style_bg_opa(pickBtn[i], LV_OPA_COVER, 0);
    lv_obj_set_style_border_width(pickBtn[i], 1, 0);
    lv_obj_add_event_cb(pickBtn[i], onPick, LV_EVENT_CLICKED, (void*)(intptr_t)i);
    pickLbl[i] = makeLabel(pickBtn[i], &font_26);
    lv_obj_center(pickLbl[i]);
  }

  btnPickCancel = makeBox(picker);
  lv_obj_set_size(btnPickCancel, CONTENT_W, PICK_CANCEL_H);
  lv_obj_set_pos(btnPickCancel, MARGIN, 480 - MARGIN - PICK_CANCEL_H);
  lv_obj_set_style_radius(btnPickCancel, PICK_CANCEL_H / 2, 0);
  lv_obj_set_style_border_width(btnPickCancel, 1, 0);
  lv_obj_set_style_bg_opa(btnPickCancel, LV_OPA_COVER, LV_STATE_PRESSED);
  lv_obj_add_flag(btnPickCancel, LV_OBJ_FLAG_CLICKABLE);
  lv_obj_add_event_cb(btnPickCancel, onPickCancel, LV_EVENT_CLICKED, nullptr);
  lblPickCancel = makeLabel(btnPickCancel, &font_24);
  lv_label_set_text(lblPickCancel, tr("Abbrechen"));
  lv_obj_center(lblPickCancel);

  pickTimer = lv_timer_create([](lv_timer_t*) { closePicker(); }, PICK_TIMEOUT_MS, nullptr);
  lv_timer_pause(pickTimer);
}

// Lage der Karte nach dem Layout des Mittelteils; nur Änderungen setzen, sonst stieße jede Runde die nächste an
static void placeAsk() {
  if (!askNatural) return;
  static int lastY = -1, lastH = -1;
  lv_area_t seg, hero;
  lv_obj_get_coords(segBg, &seg);
  lv_obj_get_coords(lv_obj_has_flag(contPower, LV_OBJ_FLAG_HIDDEN) ? contIdle : contPower, &hero);
  const int bottom = seg.y2 + 1;
  const int h = LV_MAX(askNatural, bottom - (hero.y2 + 1 + ASK_CLEAR));
  if (h == lastH && bottom - h == lastY) return;
  lastH = h;
  lastY = bottom - h;
  lv_obj_set_height(askCard, h);
  lv_obj_set_y(askCard, lastY);
}

static void onAskAnswer(lv_event_t* e) {
  if (!allowTouchChange()) return;
  const bool keep = (intptr_t)lv_event_get_user_data(e) == 1;
  closeAsk();
  if (decoCb) decoCb(keep);
  if (!keep)
    ui::setDeco(false);  // sofort wieder die gewohnte Anzeige
  else if (deco::enabled() && !lv_obj_has_flag(contPower, LV_OBJ_FLAG_HIDDEN))
    deco::fly(sleighLane());  // zum Dank einmal quer durchs Bild
}

static void buildAsk() {
  ask = makeBox(scrMain);
  lv_obj_set_size(ask, 480, 480);
  lv_obj_set_style_bg_color(ask, lv_color_black(), 0);
  lv_obj_set_style_bg_opa(ask, ASK_SCRIM, 0);
  lv_obj_add_flag(ask, LV_OBJ_FLAG_CLICKABLE);         // fängt Berührungen ab, die Tasten darunter bleiben still
  lv_obj_remove_flag(ask, LV_OBJ_FLAG_GESTURE_BUBBLE);  // kein Wischen zum nächsten Ladepunkt
  lv_obj_add_event_cb(
      ask, [](lv_event_t* e) { if (lv_event_get_target(e) == ask) closeAsk(); }, LV_EVENT_CLICKED, nullptr);
  lv_obj_add_flag(ask, LV_OBJ_FLAG_HIDDEN);

  askCard = makeBox(ask);  // anklickbar: Antippen der Karte selbst schließt nicht
  lv_obj_set_size(askCard, CONTENT_W, LV_SIZE_CONTENT);
  lv_obj_set_x(askCard, MARGIN);
  lv_obj_set_style_radius(askCard, 24, 0);
  lv_obj_set_style_bg_opa(askCard, LV_OPA_COVER, 0);
  lv_obj_set_style_border_width(askCard, 1, 0);
  lv_obj_set_style_pad_hor(askCard, ASK_PAD, 0);
  lv_obj_set_style_pad_ver(askCard, 18, 0);
  lv_obj_set_style_pad_row(askCard, 4, 0);
  lv_obj_set_flex_flow(askCard, LV_FLEX_FLOW_COLUMN);
  lv_obj_set_flex_align(askCard, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);

  lblAskTitle = makeLabel(askCard, &font_32);
  lv_label_set_text(lblAskTitle, tr("Frohe Weihnachten!"));
  lblAskText = makeLabel(askCard, &font_22);
  lv_obj_set_width(lblAskText, lv_pct(100));
  lv_label_set_long_mode(lblAskText, LV_LABEL_LONG_WRAP);
  lv_obj_set_style_text_align(lblAskText, LV_TEXT_ALIGN_CENTER, 0);
  lv_obj_set_style_text_line_space(lblAskText, 2, 0);
  lv_label_set_text(lblAskText, tr("Weihnachtsdeko bis zum\n27. Dezember behalten?"));

  lv_obj_t* row = makeBox(askCard);
  lv_obj_remove_flag(row, LV_OBJ_FLAG_CLICKABLE);
  lv_obj_set_size(row, lv_pct(100), ASK_BTN_H);
  lv_obj_set_style_margin_top(row, 12, 0);
  lv_obj_set_flex_flow(row, LV_FLEX_FLOW_ROW);
  lv_obj_set_style_pad_column(row, ASK_GAP, 0);
  static const char* const TEXT[2] = {TR_KEY("Ausschalten"), TR_KEY("Behalten")};
  for (int i = 0; i < 2; i++) {
    btnAsk[i] = makeBox(row);
    lv_obj_set_height(btnAsk[i], ASK_BTN_H);
    lv_obj_set_flex_grow(btnAsk[i], 1);
    lv_obj_set_style_radius(btnAsk[i], ASK_BTN_H / 2, 0);
    lv_obj_add_event_cb(btnAsk[i], onAskAnswer, LV_EVENT_CLICKED, (void*)(intptr_t)i);
    lblAsk[i] = makeLabel(btnAsk[i], &font_24);
    lv_label_set_text(lblAsk[i], tr(TEXT[i]));
    lv_obj_center(lblAsk[i]);
  }
  // „Ausschalten“ mit Rahmen wie „Abbrechen“ in der Auswahl, „Behalten“ gefüllt wie der gewählte Modus
  lv_obj_set_style_border_width(btnAsk[0], 1, 0);
  lv_obj_set_style_bg_opa(btnAsk[0], LV_OPA_COVER, LV_STATE_PRESSED);
  lv_obj_set_style_bg_opa(btnAsk[1], LV_OPA_COVER, 0);
  lv_obj_set_style_bg_opa(btnAsk[1], LV_OPA_80, LV_STATE_PRESSED);

  deco::cover(askCard, deco::Cap::Tile);
  lv_obj_add_event_cb(mid, [](lv_event_t*) { if (askOpen()) placeAsk(); }, LV_EVENT_LAYOUT_CHANGED, nullptr);
  askTimer = lv_timer_create([](lv_timer_t*) { closeAsk(); }, ASK_TIMEOUT_MS, nullptr);
  lv_timer_pause(askTimer);
}

static void onMessageClicked(lv_event_t*) {
  if (messageTapCb && (!touchPin || touchPin->allowsPortal())) messageTapCb();
}

static void buildMessage() {
  scrMsg = lv_obj_create(nullptr);
  lv_obj_remove_flag(scrMsg, LV_OBJ_FLAG_SCROLLABLE);
  lv_obj_add_event_cb(scrMsg, onMessageClicked, LV_EVENT_CLICKED, nullptr);

  lv_obj_t* col = makeBox(scrMsg);
  lv_obj_set_size(col, 400, LV_SIZE_CONTENT);
  lv_obj_center(col);
  lv_obj_set_flex_flow(col, LV_FLEX_FLOW_COLUMN);
  lv_obj_set_flex_align(col, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
  lv_obj_remove_flag(col, LV_OBJ_FLAG_CLICKABLE);

  lblMsgIcon = makeLabel(col, &font_icon_big);
  lblMsgTitle = makeLabel(col, &font_32);
  lv_obj_set_style_pad_top(lblMsgTitle, 16, 0);
  lblMsgText = makeLabel(col, &font_22);
  lv_obj_set_width(lblMsgText, 400);
  lv_label_set_long_mode(lblMsgText, LV_LABEL_LONG_WRAP);
  lv_obj_set_style_text_align(lblMsgText, LV_TEXT_ALIGN_CENTER, 0);
  lv_obj_set_style_text_line_space(lblMsgText, 6, 0);
  lv_obj_set_style_pad_top(lblMsgText, 12, 0);

  // Klein am unteren Rand, damit man ohne Browser sieht, ob ein Update angekommen ist
  lblMsgVersion = makeLabel(scrMsg, &font_16);
  lv_label_set_text(lblMsgVersion, "Firmware " FW_VERSION);
  lv_obj_align(lblMsgVersion, LV_ALIGN_BOTTOM_MID, 0, -20);
}

static void applyTheme() {
  const Theme& t = *theme;
  for (lv_obj_t* scr : {scrMain, scrMsg}) {
    lv_obj_set_style_bg_color(scr, t.bg, 0);
    lv_obj_set_style_bg_opa(scr, LV_OPA_COVER, 0);
  }
  lv_obj_set_style_text_color(lblTitle, t.text, 0);
  lv_obj_set_style_text_color(lblClock, t.muted, 0);
  lv_obj_set_style_text_color(lblUnit, t.muted, 0);
  lv_obj_set_style_text_color(lblBolt, t.solar, 0);
  lv_obj_set_style_text_color(lblIdleIcon, t.muted, 0);
  lv_obj_set_style_text_color(lblIdleText, t.text, 0);
  lv_obj_set_style_text_color(lblVehicle, t.muted, 0);
  lv_obj_set_style_bg_color(btnVehicle, t.pressed, LV_STATE_PRESSED);
  lv_obj_set_style_bg_opa(btnVehicle, LV_OPA_COVER, LV_STATE_PRESSED);
  lv_obj_set_style_text_color(lblBattery, t.muted, 0);
  lv_obj_set_style_text_color(lblLimit, t.text, 0);
  lv_obj_set_style_bg_color(btnLimit, t.box, 0);
  lv_obj_set_style_border_color(btnLimit, t.border, 0);
  lv_obj_set_style_bg_color(btnLimit, t.pressed, LV_STATE_PRESSED);
  lv_obj_set_style_bg_color(picker, t.bg, 0);
  lv_obj_set_style_text_color(lblPickTitle, t.text, 0);
  lv_obj_set_style_text_color(lblPickSub, t.muted, 0);
  lv_obj_set_style_text_color(lblPickLimitInfo, t.muted, 0);
  lv_obj_set_style_border_color(btnPickCancel, t.border, 0);
  lv_obj_set_style_bg_color(btnPickCancel, t.pressed, LV_STATE_PRESSED);
  lv_obj_set_style_text_color(lblPickCancel, t.text, 0);
  lv_obj_set_style_bg_color(askCard, t.box, 0);
  lv_obj_set_style_border_color(askCard, t.border, 0);
  lv_obj_set_style_text_color(lblAskTitle, t.text, 0);
  lv_obj_set_style_text_color(lblAskText, t.muted, 0);
  lv_obj_set_style_border_color(btnAsk[0], t.border, 0);
  lv_obj_set_style_bg_color(btnAsk[0], t.pressed, LV_STATE_PRESSED);
  lv_obj_set_style_text_color(lblAsk[0], t.text, 0);
  lv_obj_set_style_bg_color(btnAsk[1], t.activeBg, 0);
  lv_obj_set_style_text_color(lblAsk[1], t.activeFg, 0);
  for (int i = 0; i < 3; i++) {
    lv_obj_set_style_bg_color(tile[i], t.box, 0);
    lv_obj_set_style_text_color(tileLabel[i], t.muted, 0);
  }
  lv_obj_set_style_bg_color(segBg, t.box, 0);
  lv_obj_set_style_border_color(segBg, t.border, 0);
  lv_obj_set_style_text_color(lblStopHint, t.muted, 0);
  lv_obj_set_style_text_color(lblMsgIcon, t.muted, 0);
  lv_obj_set_style_text_color(lblMsgTitle, t.text, 0);
  lv_obj_set_style_text_color(lblMsgText, t.muted, 0);
  lv_obj_set_style_text_color(lblMsgVersion, t.muted, 0);
}

static void setVisible(lv_obj_t* o, bool visible) {
  if (visible)
    lv_obj_remove_flag(o, LV_OBJ_FLAG_HIDDEN);
  else
    lv_obj_add_flag(o, LV_OBJ_FLAG_HIDDEN);
}

static void renderSegments(ChargeMode shown, bool pending) {
  const Theme& t = *theme;
  for (int i = 0; i < 3; i++) {
    const bool active = SEG_MODES[i] == shown;
    lv_obj_set_style_bg_color(seg[i], active ? t.activeBg : t.box, 0);
    lv_obj_set_style_bg_opa(seg[i], active ? (pending ? LV_OPA_50 : LV_OPA_COVER) : LV_OPA_TRANSP, 0);
    lv_obj_set_style_bg_color(seg[i], active ? t.activeBg : t.pressed, LV_STATE_PRESSED);
    const bool filled = active && !pending;
    lv_obj_set_style_text_color(segLbl[i], filled ? t.activeFg : t.text, 0);
    lv_obj_set_style_text_color(segSub[i], filled ? t.activeFg : t.muted, 0);
    lv_obj_set_style_text_opa(segSub[i], filled ? LV_OPA_80 : LV_OPA_COVER, 0);
  }
}

// Was ein Fahrzeug im Modus Smart bekäme: die Einspeisung und, sobald der Hausakku seinen
// Vorrang (prioritySoc in evcc) erreicht hat, auch das, was gerade in den Akku geht.
// Ohne Netzleistung: PV minus Hausverbrauch
static float surplus(const EvccState& s) {
  const bool batteryYields = s.batterySoc >= 0 && s.batterySoc >= s.prioritySoc;
  const float battery = batteryYields ? s.batteryPower : LV_MAX(0.0f, s.batteryPower);
  return LV_MAX(0.0f, s.hasGrid ? -(s.gridPower + battery) : s.pvPower - s.homePower);
}

float ui::surplusPower(const EvccState& s) { return surplus(s); }

// Energiebalken wie in evcc: selbst genutzte Sonne, Akku entlädt, Netzbezug, Einspeisung – zusammen das,
// was gerade erzeugt und bezogen wird. Werte stehen im Abschnitt, sofern sie hineinpassen.
// false, wenn nichts darzustellen ist.
static bool renderFlow(const EvccState& s, bool live) {
  const Theme& t = *theme;
  float w[FLOW_COUNT];
  if (s.hasGrid) {
    w[FLOW_GRID] = LV_MAX(0.0f, s.gridPower);
    w[FLOW_FEEDIN] = LV_MAX(0.0f, -s.gridPower);
    w[FLOW_SUN] = LV_MAX(0.0f, LV_MAX(0.0f, s.pvPower) - w[FLOW_FEEDIN]);
    w[FLOW_BATTERY] = s.batterySoc >= 0 ? LV_MAX(0.0f, s.batteryPower) : 0;
  } else {
    w[FLOW_SUN] = s.chargePower * s.greenShare;
    w[FLOW_GRID] = s.chargePower - w[FLOW_SUN];
    w[FLOW_BATTERY] = w[FLOW_FEEDIN] = 0;
  }
  float total = 0;
  for (int i = 0; i < FLOW_COUNT; i++) {
    if (w[i] < 50) w[i] = 0;  // Messrauschen nicht als Splitter zeigen
    total += w[i];
  }
  if (total <= 0) return false;

  const lv_color_t bg[FLOW_COUNT] = {t.grid, t.solar, t.battery, t.feedIn};
  // Dunkle Schrift auf Grün und Gelb; auf dem Netzbezug die Gegenfarbe (hell: weiß auf Navy, dunkel: Navy auf Grau)
  const lv_color_t dark = lv_color_hex(0x28293E);
  const lv_color_t fg[FLOW_COUNT] = {night ? t.bg : lv_color_white(), dark, dark, dark};
  static const char* const ICONS[FLOW_COUNT] = {"", ICON_SUN " ", ICON_BATTERY " ", ""};
  // Eigene Quellen zuerst; Netzbezug und Einspeisung stehen dahinter.
  static constexpr FlowPart ORDER[] = {FLOW_SUN, FLOW_BATTERY, FLOW_GRID, FLOW_FEEDIN};
  float acc = 0;
  int x = 0;
  for (FlowPart i : ORDER) {
    acc += w[i];
    const int x2 = (int)lroundf(acc / total * CONTENT_W);  // aufsummiert, damit keine Rundungslücken entstehen
    const int width = x2 - x;
    setVisible(flowPart[i], width > 0);
    if (width <= 0) continue;
    lv_obj_set_pos(flowPart[i], x, 0);
    lv_obj_set_width(flowPart[i], width);
    x = x2;
    lv_obj_set_style_bg_color(flowPart[i], live ? bg[i] : t.muted, 0);
    lv_obj_set_style_bg_opa(flowPart[i], live ? LV_OPA_COVER : LV_OPA_40, 0);
    lv_obj_set_style_text_color(flowLbl[i], fg[i], 0);

    char num[16], buf[32];
    formatDecimal(num, sizeof(num), w[i] / 1000.0f);
    snprintf(buf, sizeof(buf), "%s%s kW", ICONS[i], num);
    lv_point_t size;
    lv_text_get_size(&size, buf, &font_22, 0, 0, LV_COORD_MAX, LV_TEXT_FLAG_NONE);
    if (size.x + 2 * BAR_PAD > width) {  // zu schmal: erst ohne Symbol, dann nur noch die Farbe
      snprintf(buf, sizeof(buf), "%s kW", num);
      lv_text_get_size(&size, buf, &font_22, 0, 0, LV_COORD_MAX, LV_TEXT_FLAG_NONE);
      if (size.x + 2 * BAR_PAD > width) buf[0] = 0;
    }
    lv_label_set_text(flowLbl[i], live ? buf : "");
  }
  return true;
}

// Ohne Fahrzeug: Haus, Akku-Leistung und Solarprognose. Die Sonne steht schon im Balken und kommt
// nur in eine Kachel, wenn Akku oder Prognose fehlen.
static void renderHouseTiles(const EvccState& s, bool live) {
  const Theme& t = *theme;
  const bool battery = s.batterySoc >= 0;
  // Nach Sonnenuntergang ist vom heutigen Tag nichts mehr zu erwarten – dann die Prognose für morgen
  const bool today = s.solarToday >= 1000 || (s.solarToday >= 0 && s.solarTomorrow < 0);
  const float forecast = today ? s.solarToday : s.solarTomorrow;
  const bool hasForecast = forecast >= 0;
  char num[16];
  int n = 0;
  auto add = [&](const char* label, const char* fmt) {
    lv_label_set_text(tileLabel[n], label);
    lv_label_set_text_fmt(tileValue[n], fmt, num);
    n++;
  };
  if (!battery || !hasForecast) {
    formatDecimal(num, sizeof(num), s.pvPower / 1000.0f);
    add(tr("SONNE"), "%s kW");
  }
  formatDecimal(num, sizeof(num), s.homePower / 1000.0f);
  add(tr("HAUS"), "%s kW");
  if (battery) {  // Ladestand steht oben neben der Uhr, hier die Leistung
    const bool charging = s.batteryPower <= -50, discharging = s.batteryPower >= 50;
    formatDecimal(num, sizeof(num), (charging || discharging ? fabsf(s.batteryPower) : 0) / 1000.0f);
    add(charging ? tr("AKKU LÄDT") : discharging ? tr("AKKU GIBT") : tr("AKKU"), "%s kW");
  }
  if (hasForecast && n < 3) {
    formatDecimal(num, sizeof(num), forecast / 1000.0f);
    add(today ? tr("REST HEUTE") : tr("MORGEN"), "%s kWh");
  }
  for (int i = 0; i < 3; i++) {
    setVisible(tile[i], i < n);
    lv_obj_set_style_text_color(tileValue[i], live ? t.text : t.muted, 0);
  }
}

// Beschriftungen der Kacheln auf der Ladepunktseite: Passt eine nicht (übersetzte Texte sind teils breiter),
// bekommen alle die kleinere Schrift – wie auf der Solarseite
static void fitTileLabels() {
  int shown = 0;
  for (int i = 0; i < 3; i++) shown += !lv_obj_has_flag(tile[i], LV_OBJ_FLAG_HIDDEN);
  // 14 links, 6 rechts: so viel Rand lässt die breiteste deutsche Beschriftung („REST HEUTE“)
  const int room = (CONTENT_W - (LV_MAX(shown, 1) - 1) * TILE_GAP) / LV_MAX(shown, 1) - 14 - 6;
  bool small = false;
  for (int i = 0; i < 3; i++) {
    if (lv_obj_has_flag(tile[i], LV_OBJ_FLAG_HIDDEN)) continue;
    lv_point_t size;
    lv_text_get_size(&size, lv_label_get_text(tileLabel[i]), &font_18, 0, 0, LV_COORD_MAX, LV_TEXT_FLAG_NONE);
    small |= size.x > room;
  }
  for (int i = 0; i < 3; i++) lv_obj_set_style_text_font(tileLabel[i], small ? &font_16 : &font_18, 0);
}

// Battery Boost lässt sich schalten: eingeschaltet, Auto angesteckt, Modus Smart (oder Boost läuft noch)
static bool boostable(const UiView& v) {
  const EvccState& s = v.state;
  return !v.solar && v.boostButton && s.hasBoost && s.valid && s.connected && s.batterySoc >= 0 &&
         (s.mode == ChargeMode::Smart || s.batteryBoost || v.pendingBoost == 1);
}

static bool boostShown(const UiView& v) { return v.pendingBoost >= 0 ? v.pendingBoost : v.state.batteryBoost; }

// Titel: darf bis vor das nächste Element rechts reichen (Warnsymbol, Akku-Anzeige oder Uhr).
// Ein längerer Name endet mit "…", statt unter die Akku-Anzeige zu laufen (#24).
static int titleWidth(const char* text) {
  lv_point_t size;
  lv_text_get_size(&size, text, TITLE_FONT, 0, 0, LV_COORD_MAX, LV_TEXT_FLAG_NONE);
  return size.x;
}

static void setTitle(const char* text, lv_obj_t* neighbour) {
  const int LEFT = MARGIN + 4;
  lv_obj_update_layout(scrMain);
  const int maxW = lv_obj_get_x(neighbour) - TITLE_GAP - LEFT;
  lv_obj_set_width(header, LV_MAX(HEADER_MIN_W, LEFT + maxW));

  // Selbst kürzen statt LV_LABEL_LONG_DOT: ganze Zeichen (UTF-8), kein Leerzeichen vor dem "…"
  static const char ELLIPSIS[] = "…";
  char buf[sizeof(((EvccState*)nullptr)->title) + sizeof(ELLIPSIS)];
  strlcpy(buf, text, sizeof(buf) - sizeof(ELLIPSIS) + 1);
  size_t len = strlen(buf);
  while (len && titleWidth(buf) > maxW) {
    do len--;
    while (len && ((uint8_t)buf[len] & 0xC0) == 0x80);
    while (len && buf[len - 1] == ' ') len--;
    strcpy(buf + len, ELLIPSIS);
  }
  lv_label_set_text(lblTitle, buf);
}

// Akku-Anzeige oben neben der Uhr; als Boost-Knopf mit Rahmen, bei aktivem Boost grün gefüllt
static void renderBattery(const UiView& v, bool live) {
  const Theme& t = *theme;
  const bool button = boostable(v);
  const bool on = button && boostShown(v);
  const bool pending = v.pendingBoost >= 0;
  char buf[32];
  const int iconLen = snprintf(buf, sizeof(buf), ICON_BATTERY " ");
  snprintf(buf + iconLen, sizeof(buf) - iconLen, tr("%d %%"), (int)lroundf(v.state.batterySoc));
  lv_label_set_text(lblBattery, buf);

  if (button)
    lv_obj_add_flag(btnBattery, LV_OBJ_FLAG_CLICKABLE);
  else
    lv_obj_remove_flag(btnBattery, LV_OBJ_FLAG_CLICKABLE);
  lv_obj_set_style_pad_hor(btnBattery, button ? BOOST_PAD_H : 0, 0);
  lv_obj_set_style_pad_ver(btnBattery, button ? BOOST_PAD_V : 0, 0);
  lv_obj_set_style_border_width(btnBattery, button && !on ? 2 : 0, 0);
  lv_obj_set_style_border_color(btnBattery, t.muted, 0);
  lv_obj_set_style_border_opa(btnBattery, pending ? LV_OPA_50 : LV_OPA_COVER, 0);
  lv_obj_set_style_bg_color(btnBattery, t.battery, 0);
  lv_obj_set_style_bg_opa(btnBattery, on ? (pending || !live ? LV_OPA_50 : LV_OPA_COVER) : LV_OPA_TRANSP, 0);
  lv_obj_set_style_bg_color(btnBattery, on ? t.battery : t.pressed, LV_STATE_PRESSED);
  lv_obj_set_style_bg_opa(btnBattery, LV_OPA_COVER, LV_STATE_PRESSED);
  lv_obj_set_style_text_color(lblBattery, on ? lv_color_white() : button ? t.text : t.muted, 0);
  // Text bleibt auf derselben Höhe wie die Uhr; der Rahmen wächst nach außen
  lv_obj_align_to(btnBattery, lblClock, LV_ALIGN_OUT_LEFT_BOTTOM, button ? -20 + BOOST_PAD_H / 2 : -20,
                  button ? BOOST_PAD_V : 0);
}

// Ohne Fahrzeug Sonnenüberschuss, Haus und Akku zeigen, sofern evcc eine PV-Anlage kennt (auch nachts)
static bool showHouse(const EvccState& s) { return s.valid && !s.connected && s.pvPower >= 0; }

// Anteil der Ladung aus eigener Erzeugung. evcc zählt Sonne und Hausakku zusammen (greenShare);
// hier aufgeteilt im Verhältnis von selbst genutzter Sonne und Akku-Entladung.
// Der Balken zeigt das ganze Haus, die Statuszeile den Anteil der Ladung.
static int greenShareText(const EvccState& s, char* buf, size_t len) {
  if (s.greenShare < 0) return 0;
  const float green = constrain(s.greenShare, 0.0f, 1.0f) * 100.0f;
  const float battery = s.batterySoc >= 0 ? LV_MAX(0.0f, s.batteryPower) : 0;
  const float feedIn = s.hasGrid ? LV_MAX(0.0f, -s.gridPower) : 0;
  const float sun = LV_MAX(0.0f, s.pvPower - feedIn);
  if (s.pvPower < 0 && battery < 50) return snprintf(buf, len, tr(" · %d %% Sonne"), (int)lroundf(green));  // PV unbekannt
  const float sources = (sun >= 50 ? sun : 0) + (battery >= 50 ? battery : 0);
  if (sources <= 0) return 0;  // nachts ohne Akku: kein Zusatz
  const int sunPct = (int)lroundf(green * (sun >= 50 ? sun : 0) / sources);
  const int batteryPct = (int)lroundf(green) - sunPct;
  if (sunPct > 0 && batteryPct > 0)
    {
    char sunText[12], batteryText[12];
    snprintf(sunText, sizeof(sunText), tr("%d %%"), sunPct);
    snprintf(batteryText, sizeof(batteryText), tr("%d %%"), batteryPct);
    return snprintf(buf, len, " · " ICON_SUN " %s · " ICON_BATTERY " %s", sunText, batteryText);
  }
  if (batteryPct > 0) return snprintf(buf, len, tr(" · %d %% Akku"), batteryPct);
  return snprintf(buf, len, tr(" · %d %% Sonne"), sunPct);
}

// Fahrzeug hat sein Ziel erreicht und lädt deshalb nicht weiter – egal wie viel Sonne da ist.
// Maßgeblich ist das niedrigere der beiden Limits (Ladepunkt in evcc, Fahrzeug selbst).
static bool limitReached(const EvccState& s, char* buf, size_t len) {
  // Ohne Ladestand begrenzt evcc die Energie der Ladung
  if (!s.heating && !s.socBased && s.limitEnergy > 0 && s.chargedEnergy >= s.limitEnergy * 1000.0f - 50.0f) {
    snprintf(buf, len, tr("Ladelimit erreicht"));
    return true;
  }
  if (s.vehicleSoc <= 0) return false;
  // Heizgeräte melden Ist- und Zieltemperatur
  if (s.heating) {
    if (s.limitSoc <= 0 || s.vehicleSoc < s.limitSoc) return false;
    snprintf(buf, len, tr("Zieltemperatur erreicht"));
    return true;
  }
  const bool lp = s.limitSoc > 0 && s.limitSoc < 100 && s.vehicleSoc >= s.limitSoc;
  const bool car = s.vehicleLimitSoc > 0 && s.vehicleLimitSoc < 100 && s.vehicleSoc >= s.vehicleLimitSoc;
  if (s.vehicleSoc >= 99.5f) {
    snprintf(buf, len, tr("Voll geladen"));
  } else if (lp) {
    snprintf(buf, len, tr("Ladelimit erreicht"));
  } else if (car) {
    snprintf(buf, len, tr("Limit im Fahrzeug erreicht"));
  } else {
    return false;
  }
  return true;
}

// Hängt an buf an und liefert die neue Länge; was nicht mehr passt, fällt weg
static int append(char* buf, size_t len, int n, const char* fmt, ...) {
  if (n < 0 || (size_t)n >= len - 1) return n;
  va_list args;
  va_start(args, fmt);
  const int written = vsnprintf(buf + n, len - n, fmt, args);
  va_end(args);
  return written < 0 ? n : LV_MIN(n + written, (int)len - 1);
}

// "20 kWh", "12,5 kWh"
static void formatEnergy(char* buf, size_t len, float kwh) {
  if (fabsf(kwh - roundf(kwh)) < 0.05f) {
    snprintf(buf, len, "%d kWh", (int)lroundf(kwh));
  } else {
    char num[16];
    formatDecimal(num, sizeof(num), kwh);
    snprintf(buf, len, "%s kWh", num);
  }
}

// "80 %" oder "20 kWh"
static void formatGoal(char* buf, size_t len, const chargeplan::Plan& plan) {
  if (plan.soc) snprintf(buf, len, tr("%d %%"), (int)lroundf(plan.goal));
  else formatEnergy(buf, len, plan.goal);
}

// "heute 18:30", "morgen 07:00", "Fr 07:00", ab einer Woche "02.01. 07:00"
static void formatDeparture(char* buf, size_t len, int64_t at, int64_t now) {
  static const char* const DAYS[] = {TR_KEY("Do"), TR_KEY("Fr"), TR_KEY("Sa"), TR_KEY("So"),
                                     TR_KEY("Mo"), TR_KEY("Di"), TR_KEY("Mi")};  // Tag 0 (1.1.1970) war ein Donnerstag
  const int64_t day = chargeplan::localDay(at, timezones::offsetSeconds);
  const int64_t ahead = day - chargeplan::localDay(now, timezones::offsetSeconds);
  const int minute = chargeplan::minuteOfDay(at, timezones::offsetSeconds);
  char date[12];
  const char* name = date;
  if (ahead == 0) name = tr("heute");
  else if (ahead == 1) name = tr("morgen");
  else if (ahead > 1 && ahead < 7) name = tr(DAYS[day % 7]);
  else {
    const time_t utc = (time_t)at;
    struct tm t;
    timezones::localTime(&utc, &t);
    snprintf(date, sizeof(date), "%02d.%02d.", t.tm_mday, t.tm_mon + 1);
  }
  snprintf(buf, len, "%s %02d:%02d", name, minute / 60, minute % 60);
}

static constexpr uint32_t PLAN_LATE_S = 300;  // kleinere Verspätungen sind Rechenungenauigkeit

static void renderStatus(const UiView& v, bool house, char* buf, size_t len, lv_color_t& color) {
  const EvccState& s = v.state;
  const Theme& t = *theme;
  color = t.muted;
  char tmp[40];
  const bool planned = v.planButton && v.now && s.nextPlan.time && !s.heating;
  const bool planLate = planned && s.planOverrun >= PLAN_LATE_S;

  if (v.flash) {
    color = t.error;
    snprintf(buf, len, "%s", tr(v.flash));
  } else if (!v.wifiConnected) {
    color = t.error;
    snprintf(buf, len, tr("Keine WLAN-Verbindung"));
  } else if (v.stale) {
    color = t.error;
    if (s.valid && v.lastUpdate[0])
      snprintf(buf, len, tr("evcc nicht erreichbar · Stand %s"), v.lastUpdate);
    else
      snprintf(buf, len, millis() > STALE_AFTER_MS ? tr("evcc nicht erreichbar") : tr("Verbinde mit evcc …"));
  } else if (s.missing) {
    color = t.warn;
    snprintf(buf, len, tr("Diese Nummer gibt es in evcc nicht"));
  } else if (v.pendingMode != ChargeMode::None) {
    snprintf(buf, len, tr("Modus wird gesetzt …"));
  } else if (v.pendingBoost >= 0) {
    snprintf(buf, len, v.pendingBoost ? tr("Boost wird eingeschaltet …") : tr("Boost wird ausgeschaltet …"));
  } else if (v.pendingVehicle) {
    snprintf(buf, len, tr("Fahrzeug wird gewechselt …"));
  } else if (v.pendingLimit >= 0) {
    snprintf(buf, len, tr("Ladelimit wird gesetzt …"));
  } else if (v.pendingPhases) {
    snprintf(buf, len, tr("Phasenwahl wird gesetzt …"));
  } else if (s.mode == ChargeMode::Off) {
    color = t.warn;
    snprintf(buf, len, tr("Ladepunkt ist aus – Modus wählen"));
  } else if (v.pendingCo2) {
    snprintf(buf, len, tr("CO2-Grenze wird gesetzt …"));
  } else if (v.pendingPrice) {
    snprintf(buf, len, tr("Preisgrenze wird gesetzt …"));
  } else if (v.pendingPlan) {
    snprintf(buf, len, tr("Ladeplan wird gesetzt …"));
  } else if (!s.connected && house && s.minChargePower > 0) {
    // Hilft bei der Entscheidung: reicht die Sonne gerade für Smart?
    if (surplus(s) >= s.minChargePower) {
      color = t.solarText;
      snprintf(buf, len, tr("Überschuss reicht für Smart"));
    } else {
      formatDecimal(tmp, sizeof(tmp), s.minChargePower / 1000.0f);
      snprintf(buf, len, tr("Smart startet ab %s kW Überschuss"), tmp);
    }
  } else if (!s.connected && house) {
    snprintf(buf, len, tr("Sonnenüberschuss"));
  } else if (!s.connected) {
    snprintf(buf, len, tr("Modus für die nächste Ladung wählen"));
  } else if (planLate) {
    color = t.warn;
    formatDeparture(tmp, sizeof(tmp), s.nextPlan.time + s.planOverrun, v.now);
    snprintf(buf, len, s.charging ? tr("Lädt · Ziel erst %s") : tr("Ladeplan: Ziel erst %s"), tmp);
  } else if (s.charging) {
    int n = append(buf, len, 0, s.heating ? tr("Heizt") : tr("Lädt"));
    if (s.phasesActive > 0) n = append(buf, len, n, tr(" · %d-phasig"), s.phasesActive);
    if (!strcmp(s.pvAction, "disable") && s.pvRemaining > 0) {
      // Die Warnung verdrängt den Sonnenanteil – beides zusammen passt nicht in die Zeile
      formatCountdown(tmp, sizeof(tmp), s.pvRemaining);
      append(buf, len, n, tr(" · stoppt in %s"), tmp);
      color = t.warn;
    } else if (s.batteryBoost) {
      append(buf, len, n, tr(" · Akku hilft mit"));
    } else if (greenShareText(s, tmp, sizeof(tmp)) > 0) {
      append(buf, len, n, "%s", tmp);
    }
  } else if (planned && s.nextPlan.time > v.now) {
    char goal[20];
    formatGoal(goal, sizeof(goal), s.nextPlan);
    formatDeparture(tmp, sizeof(tmp), s.nextPlan.time, v.now);
    snprintf(buf, len, tr("Ladeplan: %s bis %s"), goal, tmp);
  } else if (limitReached(s, tmp, sizeof(tmp))) {
    color = t.solarText;
    snprintf(buf, len, "%s", tmp);
  } else if (!strcmp(s.pvAction, "enable") && s.pvRemaining > 0) {
    formatCountdown(tmp, sizeof(tmp), s.pvRemaining);
    color = t.solarText;
    snprintf(buf, len, tr("Genug Sonne – Start in %s"), tmp);
  } else if (s.mode == ChargeMode::Smart && s.smartCostActive) {
    snprintf(buf, len, s.smartCostCo2 ? tr("CO2-armer Strom verfügbar") : tr("Günstiger Strom verfügbar"));
  } else if (s.mode == ChargeMode::Smart && s.smartCostIn > 0) {
    // Wie evcc: der Beginn des Zeitfensters, keine Zusage, dass das Auto dann lädt
    hints::formatWait(tmp, sizeof(tmp), s.smartCostIn);
    snprintf(buf, len, s.smartCostCo2 ? tr("CO2-armer Strom in %s") : tr("Günstiger Strom in %s"), tmp);
  } else if (s.mode == ChargeMode::Smart) {
    snprintf(buf, len, tr("Wartet auf Sonnenüberschuss"));
  } else if (s.planActive || s.smartCostActive) {
    snprintf(buf, len, tr("Wartet auf günstigen Zeitpunkt"));
  } else {
    snprintf(buf, len, s.heating ? tr("Heizt gerade nicht") : tr("Verbunden · lädt gerade nicht"));
  }
}

// Ladelimit neben der Fahrzeugzeile: Prozent, wenn evcc den Ladestand kennt, sonst Energie der Ladung
static bool limitShown(const UiView& v) {
  const EvccState& s = v.state;
  return v.limitButton && s.valid && s.connected && !s.heating;
}

// Angezeigtes Limit: das angefragte, bis evcc es bestätigt. Prozent: 100 = voll, Energie: 0 = keins
static float limitValue(const UiView& v) {
  if (v.pendingLimit >= 0) return v.pendingLimit;
  if (!v.state.socBased) return v.state.limitEnergy;
  return v.state.limitSoc > 0 ? v.state.limitSoc : 100;
}

static void formatLimit(const UiView& v, char* buf, size_t len, bool inMenu) {
  const float value = limitValue(v);
  if (v.state.socBased) {
    snprintf(buf, len, inMenu ? tr("%d %%") : tr("Limit %d %%"), (int)lroundf(value));
  } else if (value > 0) {
    char num[20];
    formatEnergy(num, sizeof(num), value);
    snprintf(buf, len, inMenu ? "%s" : tr("Limit %s"), num);
  } else {
    snprintf(buf, len, "%s", tr("Kein Limit"));
  }
}

// Text und Platzbedarf der Taste neben dem Fahrzeug.
static int renderLimitButton(const UiView& v, bool shared) {
  char buf[32];
  if (shared) strcpy(buf, ICON_SETTINGS);
  else formatLimit(v, buf, sizeof(buf), false);
  lv_label_set_text(lblLimit, buf);
  lv_obj_set_style_text_opa(lblLimit, !shared && v.pendingLimit >= 0 ? LV_OPA_50 : LV_OPA_COVER, 0);
  lv_point_t size;
  lv_text_get_size(&size, buf, &font_22, 0, 0, LV_COORD_MAX, LV_TEXT_FLAG_NONE);
  return size.x + 2 * LIMIT_PAD + 2 + LIMIT_GAP;
}

static const char* phaseName(int value) { return value == 0 ? "Auto" : value == 1 ? "1P" : "3P"; }

// "19,0 ct/kWh" in der Währung von evcc
static void formatPriceLimit(char* buf, size_t len, double value) {
  gridprice::Price price = lastView.state.gridPrice;
  price.value = value;
  gridprice::format(buf, len, price, gridprice::Detail::PerKwh, lang::decimal());
}

static void renderChargingPicker() {
  const UiView& v = lastView;
  const Theme& t = *theme;
  lv_label_set_text(lblPickTitle, tr("Lade-Einstellungen"));
  lv_label_set_text(lblPickSub, "");
  const bool limit = limitShown(v);
  const bool rows[] = {limit, co2Shown(v) || priceShown(v), phasesShown(v), planShown(v)};
  const bool full = rows[0] && rows[1] && rows[2] && rows[3];  // vier Zeilen passen nur flacher
  if (limit) {
    char value[24];
    formatLimit(v, value, sizeof(value), true);
    lv_label_set_text_fmt(pickLbl[0], "%s: %s", tr("Ladelimit"), value);
  }
  const double co2Value = v.state.co2Limit.value;
  const pricelimit::Limit& price = v.state.priceLimit;
  if (priceShown(v) && !price.set) {
    lv_label_set_text(pickLbl[1], tr("Preisgrenze"));
  } else if (priceShown(v)) {
    char value[40];
    formatPriceLimit(value, sizeof(value), price.value);
    lv_label_set_text_fmt(pickLbl[1], "%s: %s", tr("Preisgrenze"), value);
  } else if (rows[1] && co2Value == co2::UNSET) {
    lv_label_set_text(pickLbl[1], tr("CO2-Grenze"));
  } else if (rows[1]) {
    char value[24];
    if (co2Value == lround(co2Value)) snprintf(value, sizeof(value), "%ld", lround(co2Value));
    else formatDecimal(value, sizeof(value), co2Value);
    lv_label_set_text_fmt(pickLbl[1], "%s: %s g/kWh", tr("CO2-Grenze"), value);
  }
  if (rows[2])
    lv_label_set_text_fmt(pickLbl[2], "%s: %s", tr("Phasenwahl"), phaseName(v.state.phaseSelection.configured));
  if (rows[3] && v.state.plan.time) {
    char when[24], goal[20];
    formatDeparture(when, sizeof(when), v.state.plan.time, v.now);
    formatGoal(goal, sizeof(goal), v.state.plan);
    lv_label_set_text_fmt(pickLbl[3], tr("Ladeplan: %s, %s"), when, goal);
  } else if (rows[3]) {
    lv_label_set_text(pickLbl[3], tr("Ladeplan"));
  }
  const int height = full ? 58 : 72, gap = full ? 10 : PICK_GAP;
  for (int i = 0; i < PICK_MAX; i++) {
    const bool shown = i < 4 && rows[i];
    setVisible(pickBtn[i], shown);
    if (!shown) continue;
    const bool enabled = i == 0 || (i == 1 ? canEditCo2(v) || canEditPrice(v) : i == 2 ? canEditPhases(v) : canEditPlan(v));
    const bool pending = i == 0 && v.pendingLimit >= 0;
    // Der Ladeplan steht oben, die übrigen Zeilen folgen in ihrer Reihenfolge
    int row = i < 3 && rows[3];
    for (int k = 0; k < i && i < 3; k++) row += rows[k];
    lv_obj_set_size(pickBtn[i], CONTENT_W, height);
    lv_obj_set_pos(pickBtn[i], MARGIN, PICK_TOP + row * (height + gap));
    if (enabled) lv_obj_add_flag(pickBtn[i], LV_OBJ_FLAG_CLICKABLE);
    else lv_obj_remove_flag(pickBtn[i], LV_OBJ_FLAG_CLICKABLE);
    lv_obj_set_style_bg_color(pickBtn[i], t.box, 0);
    lv_obj_set_style_bg_color(pickBtn[i], t.pressed, LV_STATE_PRESSED);
    lv_obj_set_style_border_color(pickBtn[i], t.border, 0);
    // Ein langer Ladeplan ("morgen 07:00, 12,5 kWh") passt nur in der kleineren Schrift in die Zeile
    lv_point_t size;
    lv_text_get_size(&size, lv_label_get_text(pickLbl[i]), &font_26, 0, 0, LV_COORD_MAX, LV_TEXT_FLAG_NONE);
    lv_obj_set_style_text_font(pickLbl[i], size.x > CONTENT_W - 20 ? &font_22 : &font_26, 0);
    lv_obj_set_style_text_color(pickLbl[i], t.text, 0);
    lv_obj_set_style_text_opa(pickLbl[i], enabled && !pending ? LV_OPA_COVER : LV_OPA_50, 0);
  }
}

static void renderCo2Picker() {
  const Theme& t = *theme;
  lv_label_set_text(lblPickTitle, tr("CO2-Grenze"));
  if (!co2Edited && co2Before == co2::UNSET)
    lv_label_set_text(lblPickSub, tr("Kein Limit"));
  else if (!co2Edited && co2Before != co2Draft) {
    char value[24];
    formatDecimal(value, sizeof(value), co2Before);
    lv_label_set_text_fmt(lblPickSub, "%s g/kWh", value);
  } else
    lv_label_set_text_fmt(lblPickSub, "%d g/kWh", co2Draft);
  for (int i = 0; i < PICK_MAX; i++) {
    setVisible(pickBtn[i], i <= CO2_SAVE);
    if (i > CO2_SAVE) continue;
    const int w = (CONTENT_W - 2 * PICK_GAP) / 3;
    const bool save = i == CO2_SAVE;
    const bool enabled = !save || (co2Edited && co2Draft != co2Before);
    lv_obj_set_size(pickBtn[i], save ? CONTENT_W : w, 72);
    lv_obj_set_pos(pickBtn[i], MARGIN + (i % 3) * (w + PICK_GAP), PICK_TOP + (i / 3) * (72 + PICK_GAP));
    lv_obj_set_style_text_font(pickLbl[i], &font_26, 0);
    if (save)
      lv_label_set_text(pickLbl[i], tr("Speichern"));
    else
      lv_label_set_text_fmt(pickLbl[i], "%+d", CO2_STEPS[i]);
    if (enabled)
      lv_obj_add_flag(pickBtn[i], LV_OBJ_FLAG_CLICKABLE);
    else
      lv_obj_remove_flag(pickBtn[i], LV_OBJ_FLAG_CLICKABLE);
    lv_obj_set_style_bg_color(pickBtn[i], t.box, 0);
    lv_obj_set_style_bg_color(pickBtn[i], t.pressed, LV_STATE_PRESSED);
    lv_obj_set_style_border_color(pickBtn[i], t.border, 0);
    lv_obj_set_style_text_color(pickLbl[i], t.text, 0);
    lv_obj_set_style_text_opa(pickLbl[i], enabled ? LV_OPA_COVER : LV_OPA_30, 0);
  }
}

static void renderPricePicker() {
  const Theme& t = *theme;
  lv_label_set_text(lblPickTitle, tr("Preisgrenze"));
  if (priceDraft == pricelimit::NONE) {
    lv_label_set_text(lblPickSub, tr("Keine Grenze"));
  } else {
    char value[40];
    formatPriceLimit(value, sizeof(value), priceEdited ? priceDraft / 1000.0 : priceBefore.value);
    lv_label_set_text(lblPickSub, value);
  }
  const int third = (CONTENT_W - 2 * PICK_GAP) / 3, half = (CONTENT_W - PICK_GAP) / 2;
  for (int i = 0; i < PICK_MAX; i++) {
    setVisible(pickBtn[i], i <= PRICE_SAVE);
    if (i > PRICE_SAVE) continue;
    const bool step = i < PRICE_NONE;
    const bool enabled = step || (i == PRICE_NONE ? priceDraft != pricelimit::NONE
                                                  : priceEdited && !pricelimit::confirmed(priceBefore, priceDraft));
    const int w = step ? third : half, column = step ? i % 3 : i - PRICE_NONE, row = step ? i / 3 : 2;
    lv_obj_set_size(pickBtn[i], w, 72);
    lv_obj_set_pos(pickBtn[i], MARGIN + column * (w + PICK_GAP), PICK_TOP + row * (72 + PICK_GAP));
    lv_obj_set_style_text_font(pickLbl[i], &font_26, 0);
    if (step) {
      // Beschriftung in der angezeigten Einheit: ±10, ±1, ±0,1 ct bzw. ±1, ±0,1, ±0,01
      const bool sub = priceSubunit();
      char text[12];
      snprintf(text, sizeof(text), "%+.*f", sub ? column / 2 : column,
               pricelimit::step(i, sub) / (sub ? 10.0 : 1000.0));
      if (char* point = strchr(text, '.')) *point = lang::decimal();
      lv_label_set_text(pickLbl[i], text);
    } else {
      lv_label_set_text(pickLbl[i], i == PRICE_NONE ? tr("Keine Grenze") : tr("Speichern"));
    }
    if (enabled)
      lv_obj_add_flag(pickBtn[i], LV_OBJ_FLAG_CLICKABLE);
    else
      lv_obj_remove_flag(pickBtn[i], LV_OBJ_FLAG_CLICKABLE);
    lv_obj_set_style_bg_color(pickBtn[i], t.box, 0);
    lv_obj_set_style_bg_color(pickBtn[i], t.pressed, LV_STATE_PRESSED);
    lv_obj_set_style_border_color(pickBtn[i], t.border, 0);
    lv_obj_set_style_text_color(pickLbl[i], t.text, 0);
    lv_obj_set_style_text_opa(pickLbl[i], enabled ? LV_OPA_COVER : LV_OPA_30, 0);
  }
}

static void renderPlanPicker() {
  const Theme& t = *theme;
  lv_label_set_text(lblPickTitle, tr("Ladeplan"));
  if (planNone) {
    lv_label_set_text(lblPickSub, tr("Kein Plan"));
  } else {
    char when[24], goal[20];
    formatDeparture(when, sizeof(when), planDraft.time, lastView.now);
    formatGoal(goal, sizeof(goal), planDraft);
    lv_label_set_text_fmt(lblPickSub, tr("Abfahrt %s · Ziel %s"), when, goal);
  }
  const int quarter = (CONTENT_W - 3 * PICK_GAP) / 4, half = (CONTENT_W - PICK_GAP) / 2;
  for (int i = 0; i < PICK_MAX; i++) {
    setVisible(pickBtn[i], true);
    const bool step = i < PLAN_NONE;
    const bool enabled = step || (i == PLAN_NONE ? planBefore.time && !planNone
                                                 : planNone || !chargeplan::same(planBefore, planDraft));
    const int w = step ? quarter : half, column = step ? i % 4 : i - PLAN_NONE, row = step ? i / 4 : 2;
    lv_obj_set_size(pickBtn[i], w, 72);
    lv_obj_set_pos(pickBtn[i], MARGIN + column * (w + PICK_GAP), PICK_TOP + row * (72 + PICK_GAP));
    lv_obj_set_style_text_font(pickLbl[i], step ? &font_22 : &font_26, 0);
    if (i < 4) {
      const int minutes = PLAN_MINUTES[i];
      if (minutes % 60) lv_label_set_text_fmt(pickLbl[i], "%+d min", minutes);
      else lv_label_set_text_fmt(pickLbl[i], "%+d h", minutes / 60);
    } else if (step) {
      lv_label_set_text_fmt(pickLbl[i], planDraft.soc ? tr("%+d %%") : "%+d", (planDraft.soc ? PLAN_SOC : PLAN_ENERGY)[i - 4]);
    } else {
      lv_label_set_text(pickLbl[i], i == PLAN_NONE ? tr("Kein Plan") : tr("Speichern"));
    }
    if (enabled)
      lv_obj_add_flag(pickBtn[i], LV_OBJ_FLAG_CLICKABLE);
    else
      lv_obj_remove_flag(pickBtn[i], LV_OBJ_FLAG_CLICKABLE);
    lv_obj_set_style_bg_color(pickBtn[i], t.box, 0);
    lv_obj_set_style_bg_color(pickBtn[i], t.pressed, LV_STATE_PRESSED);
    lv_obj_set_style_border_color(pickBtn[i], t.border, 0);
    lv_obj_set_style_text_color(pickLbl[i], t.text, 0);
    lv_obj_set_style_text_opa(pickLbl[i], enabled ? LV_OPA_COVER : LV_OPA_30, 0);
  }
}

static void renderPhasePicker() {
  const Theme& t = *theme;
  lv_label_set_text(lblPickTitle, tr("Phasenwahl"));
  const int active = lastView.state.phasesActive;
  if (active > 0) lv_label_set_text_fmt(lblPickSub, "%s: %d", tr("Aktive Phasen"), active);
  else lv_label_set_text_fmt(lblPickSub, "%s: –", tr("Aktive Phasen"));
  const int w = (CONTENT_W - 2 * PICK_GAP) / 3;
  for (int i = 0; i < PICK_MAX; i++) {
    setVisible(pickBtn[i], i < 3);
    if (i >= 3) continue;
    const bool selected = PHASE_OPTIONS[i] == phaseBefore;
    lv_obj_set_size(pickBtn[i], w, 72);
    lv_obj_set_pos(pickBtn[i], MARGIN + i * (w + PICK_GAP), PICK_TOP);
    if (selected) lv_obj_remove_flag(pickBtn[i], LV_OBJ_FLAG_CLICKABLE);
    else lv_obj_add_flag(pickBtn[i], LV_OBJ_FLAG_CLICKABLE);
    lv_obj_set_style_bg_color(pickBtn[i], selected ? t.activeBg : t.box, 0);
    lv_obj_set_style_bg_color(pickBtn[i], selected ? t.activeBg : t.pressed, LV_STATE_PRESSED);
    lv_obj_set_style_border_color(pickBtn[i], selected ? t.activeBg : t.border, 0);
    lv_label_set_text(pickLbl[i], phaseName(PHASE_OPTIONS[i]));
    lv_obj_set_style_text_font(pickLbl[i], &font_26, 0);
    lv_obj_set_style_text_color(pickLbl[i], selected ? t.activeFg : t.text, 0);
    lv_obj_set_style_text_opa(pickLbl[i], LV_OPA_COVER, 0);
  }
}

static void renderPicker() {
  const UiView& v = lastView;
  const EvccState& s = v.state;
  const bool showLimitInfo = pickPage == Picker::Limit && !pickerEnergy && v.pendingLimit < 0 && s.explicitLimitSoc100;
  setVisible(lblPickLimitInfo, showLimitInfo);
  lv_label_set_text(lblPickCancel, pickFromCharging && chargingSettingsShown(lastView) ? tr("Zurück") : tr("Abbrechen"));
  if (pickPage == Picker::Charging) return renderChargingPicker();
  if (pickPage == Picker::Co2) return renderCo2Picker();
  if (pickPage == Picker::Price) return renderPricePicker();
  if (pickPage == Picker::Phases) return renderPhasePicker();
  if (pickPage == Picker::Plan) return renderPlanPicker();
  lv_label_set_text(lblPickTitle, tr("Ladelimit"));
  const Theme& t = *theme;
  const int count = pickerEnergy ? (int)(sizeof(PICK_ENERGY) / sizeof(PICK_ENERGY[0]))
                                 : (int)(sizeof(PICK_SOC) / sizeof(PICK_SOC[0]));
  const int rows = (count + 2) / 3;
  const int top = PICK_TOP + (showLimitInfo ? 18 : 0);
  const int areaH = 480 - MARGIN - PICK_CANCEL_H - PICK_GAP - 4 - top;
  const int w = (CONTENT_W - 2 * PICK_GAP) / 3;
  const int h = (areaH - (rows - 1) * PICK_GAP) / rows;
  const float current = limitValue(v);
  char buf[64], num[20];

  if (pickerEnergy) {
    formatDecimal(num, sizeof(num), s.chargedEnergy / 1000.0f);
    snprintf(buf, sizeof(buf), tr("Für diese Ladung · bisher %s kWh"), num);
  } else if (s.vehicleSoc > 0) {
    snprintf(buf, sizeof(buf), tr("%s%sjetzt %d %%"), s.vehicleTitle, s.vehicleTitle[0] ? " · " : "",
             (int)lroundf(s.vehicleSoc));
  } else {
    snprintf(buf, sizeof(buf), "%s", s.vehicleTitle[0] ? s.vehicleTitle : tr("Laden bis"));
  }
  lv_label_set_text(lblPickSub, buf);
  if (showLimitInfo) {
    // Letztes von evcc gemeldetes Autolimit; weder die Einstellung noch der Plan sind eine Ladeprognose.
    const int car = s.vehicleLimitSoc > 0 && s.vehicleLimitSoc < 100 ? lroundf(s.vehicleLimitSoc) : 0;
    if (car > 0 && car < 100)
      lv_label_set_text_fmt(lblPickLimitInfo, tr("evcc-Limit: 100 %% · Auto: %d %%"), car);
    else
      lv_label_set_text(lblPickLimitInfo, tr("evcc-Limit: 100 %"));
  }

  for (int i = 0; i < PICK_MAX; i++) {
    setVisible(pickBtn[i], i < count);
    if (i >= count) continue;
    const float value = (pickerEnergy ? PICK_ENERGY : PICK_SOC)[i];
    lv_obj_set_size(pickBtn[i], w, h);
    lv_obj_set_pos(pickBtn[i], MARGIN + (i % 3) * (w + PICK_GAP), top + (i / 3) * (h + PICK_GAP));
    if (!pickerEnergy)
      snprintf(buf, sizeof(buf), tr("%d %%"), (int)value);
    else if (value > 0)
      formatEnergy(buf, sizeof(buf), value);
    else
      snprintf(buf, sizeof(buf), tr("Kein Limit"));
    lv_label_set_text(pickLbl[i], buf);
    lv_obj_set_style_text_font(pickLbl[i], !pickerEnergy ? &font_32 : value > 0 ? &font_24 : &font_22, 0);
    // Weniger als schon geladen ergibt kein sinnvolles Energielimit
    const bool enabled = !pickerEnergy || value == 0 || value * 1000.0f > s.chargedEnergy;
    const bool active = fabsf(value - current) < 0.05f;
    if (enabled)
      lv_obj_add_flag(pickBtn[i], LV_OBJ_FLAG_CLICKABLE);
    else
      lv_obj_remove_flag(pickBtn[i], LV_OBJ_FLAG_CLICKABLE);
    lv_obj_set_style_bg_color(pickBtn[i], active ? t.activeBg : t.box, 0);
    lv_obj_set_style_bg_color(pickBtn[i], active ? t.activeBg : t.pressed, LV_STATE_PRESSED);
    lv_obj_set_style_border_color(pickBtn[i], active ? t.activeBg : t.border, 0);
    lv_obj_set_style_text_color(pickLbl[i], active ? t.activeFg : t.text, 0);
    lv_obj_set_style_text_opa(pickLbl[i], enabled ? LV_OPA_COVER : LV_OPA_30, 0);
  }
}

static void renderDots(const UiView& v) {
  const Theme& t = *theme;
  const bool multi = v.pageCount > 1;
  setVisible(dots, multi);
  const int solarBottom = 480 - MARGIN - (multi ? SOLAR_DOTS_RESERVE : 0);
  const int footer = multi ? DOTS_BOTTOM + DOT + DOTS_GAP : LOADPOINT_SEG_BOTTOM;
  const int loadpointSegY = 480 - footer - LOADPOINT_SEG_H;
  lv_obj_set_y(segBg, loadpointSegY);
  lv_obj_set_height(segBg, LOADPOINT_SEG_H);
  lv_obj_align(lblStopHint, LV_ALIGN_TOP_MID, 0, loadpointSegY - STOP_HINT_GAP - font_16.line_height);
  setVisible(lblStopHint, canStop(v));
  // Die Solarseite hat keine Modustasten: ihre Mitte reicht bis dorthin, wo sie sonst enden
  const bool fullPage = v.solar || v.loadManagement;
  setVisible(segBg, !fullPage && !v.overview);
  if (fullPage) lv_obj_add_flag(mid, LV_OBJ_FLAG_OVERFLOW_VISIBLE);
  else lv_obj_remove_flag(mid, LV_OBJ_FLAG_OVERFLOW_VISIBLE);
  // Den Platz auch bei ausgeblendetem Hinweis lassen, damit der Inhalt beim Moduswechsel nicht springt.
  lv_obj_set_height(mid, (fullPage ? solarBottom : loadpointSegY - STOP_HINT_RESERVE) - HEADER_H);
  for (int i = 0; i < MAX_DISPLAY_PAGES; i++) {
    setVisible(dot[i], i < v.pageCount);
    lv_obj_set_style_bg_color(dot[i], i == v.page ? t.text : t.muted, 0);
    lv_obj_set_style_bg_opa(dot[i], i == v.page ? LV_OPA_COVER : LV_OPA_50, 0);
  }
}

// "18,2 kWh"; ab 100 kWh ohne Nachkommastelle, damit es in die Kachel passt
static void formatTileEnergy(char* buf, size_t len, float kwh) {
  if (kwh >= 99.95f) {
    snprintf(buf, len, "%d kWh", (int)lroundf(kwh));
  } else {
    char num[16];
    formatDecimal(num, sizeof(num), kwh);
    snprintf(buf, len, "%s kWh", num);
  }
}

// Solarseite: Erzeugung je Stunde. Vergangene Stunden zeigen das Erzeugte, kommende die Prognose,
// die laufende beides übereinander.
static void renderChart(const UiView& v) {
  const EvccSolar& d = v.solarData;
  int first = 6, last = 20;
  for (int h = 0; h < 24; h++) {
    if (d.hourEnergy[h] < CHART_NONE && d.hourForecast[h] < CHART_NONE) continue;
    first = LV_MIN(first, h);
    last = LV_MAX(last, h);
  }
  const int n = last - first + 1;
  const int gap = n <= 15 ? 7 : n <= 19 ? 5 : 4;
  const int w = (CONTENT_W - (n - 1) * gap) / n;
  float max = 0.5f;  // an trüben Tagen nicht jede Kleinigkeit auf volle Höhe ziehen
  for (int h = first; h <= last; h++) max = LV_MAX(max, LV_MAX(d.hourEnergy[h], d.hourForecast[h]));
  auto height = [&](float kwh) { return LV_CLAMP(CHART_MIN, (int)lroundf(kwh / max * CHART_H), CHART_H); };

  chartModel.count = n;
  chartModel.width = w;
  chartModel.axisCount = 0;
  for (int i = 0; i < n; i++) {
    const int h = first + i;
    const float made = d.hourEnergy[h], forecast = d.hourForecast[h];
    const bool past = v.hour < 0 || h < v.hour, current = h == v.hour;
    ChartBar& bar = chartModel.bar[i];
    bar.x = (int)lroundf((float)i * (CONTENT_W - w) / (n - 1));
    bar.height = height(past ? made : current ? LV_MAX(made, forecast) : forecast);
    bar.solid = past && made >= CHART_NONE;
    bar.filled = current && made >= CHART_NONE ? LV_MIN(bar.height, height(made)) : 0;
    if (h % 3 == 0 && chartModel.axisCount < CHART_AXIS) {
      chartModel.axisX[chartModel.axisCount] = bar.x + w / 2;
      snprintf(chartModel.axisText[chartModel.axisCount], sizeof(chartModel.axisText[0]), "%d", h);
      chartModel.axisCount++;
    }
  }
  lv_obj_invalidate(chartBlock);
}

static void renderPlants(const EvccSolar& d, const pv::Peaks* peaks) {
  static constexpr int NAME_W = CONTENT_W - 130;  // Platz für "12,4 kW" rechts
  static constexpr pv::Peaks noPeaks = {};
  float fractions[MAX_PV_PLANTS];
  pv::scaleBars(d.plantId, d.plantPower, d.plantCount, d.plantTotal, peaks ? *peaks : noPeaks, fractions);
  plantModel.count = d.plantCount;
  char num[16];
  for (int i = 0; i < d.plantCount; i++) {
    const float power = LV_MAX(0.0f, d.plantPower[i]);
    // Zu lange Namen kürzen, bis sie mit "…" in die Zeile passen (ganze UTF-8-Zeichen)
    char* name = plantModel.name[i];
    strlcpy(name, d.plantTitle[i], sizeof(d.plantTitle[0]));
    size_t len = strlen(name);
    lv_point_t size;
    lv_text_get_size(&size, name, &font_22, 0, 0, LV_COORD_MAX, LV_TEXT_FLAG_NONE);
    while (size.x > NAME_W && len > 1) {
      do len--;
      while (len > 0 && ((uint8_t)name[len] & 0xC0) == 0x80);
      strcpy(name + len, "…");
      lv_text_get_size(&size, name, &font_22, 0, 0, LV_COORD_MAX, LV_TEXT_FLAG_NONE);
    }
    formatDecimal(num, sizeof(num), power / 1000.0f);
    snprintf(plantModel.value[i], sizeof(plantModel.value[0]), "%s kW", num);
    const int width = (int)lroundf(fractions[i] * CONTENT_W);
    plantModel.filled[i] = width >= PLANT_TRACK_H ? width : 0;  // schmaler ließe sich die Rundung nicht zeichnen
  }
  lv_obj_set_height(plantsBlock, 16 + d.plantCount * plantRowH() + (d.plantCount - 1) * PLANT_GAP);
  lv_obj_invalidate(plantsBlock);
}

// Solarseite hinter den Ladepunkten: was die Sonne gerade bringt, der Tag je Stunde bzw. die
// Leistung je Anlage, darunter heute, Rest und morgen. Keine Tasten – hier gibt es nichts zu schalten.
static void renderSolar(const UiView& v, bool live) {
  const EvccState& s = v.state;
  const EvccSolar& d = v.solarData;
  const Theme& t = *theme;
  char buf[64];

  closePicker();
  const bool data = s.valid && s.pvPower >= 0;
  lv_obj_remove_flag(btnVehicle, LV_OBJ_FLAG_CLICKABLE);
  lv_obj_set_style_text_opa(lblVehicle, LV_OPA_COVER, 0);
  setVisible(btnLimit, false);
  setVisible(btnVehicle, data);
  setVisible(rowVehicle, data);
  setVisible(contPower, data);
  setVisible(contIdle, !data);
  setVisible(barBlock, false);
  setVisible(circuitsViewport, false);
  // Bausteine aus den Einstellungen (/solar). Was evcc nicht liefert, fällt auf die Erzeugung zurück.
  uint8_t big = v.solarBig;
  if ((big == SOLAR_BIG_GRID && !s.hasGrid) || (big == SOLAR_BIG_BATTERY && s.batterySoc < 0)) big = SOLAR_BIG_PV;
  uint8_t midSel = v.solarMid;
  if (midSel == SOLAR_MID_AUTO) midSel = big == SOLAR_BIG_SURPLUS ? SOLAR_MID_FLOW : SOLAR_MID_PLANTS;
  // Einzelne Anlagen gibt es nur bei mehreren; sonst steht dort der Tagesverlauf
  const bool rows = data && live && midSel == SOLAR_MID_PLANTS && d.plantCount >= 2;
  if (data) {
    float power = LV_MAX(0.0f, s.pvPower);
    const char* label = tr("Erzeugung jetzt");
    const char* icon = ICON_SUN;
    switch (big) {
      case SOLAR_BIG_SURPLUS:
        power = surplus(s);
        label = tr("Überschuss jetzt");
        break;
      case SOLAR_BIG_HOME:
        power = LV_MAX(0.0f, s.homePower);
        label = tr("Verbrauch jetzt");
        icon = ICON_HOME;
        break;
      case SOLAR_BIG_GRID:
        power = fabsf(s.gridPower);
        label = s.gridPower >= 50 ? tr("Netzbezug jetzt") : s.gridPower <= -50 ? tr("Einspeisung jetzt") : tr("Netz jetzt");
        icon = ICON_GRID;
        break;
      case SOLAR_BIG_BATTERY:
        power = fabsf(s.batteryPower);
        label = s.batteryPower <= -50 ? tr("Akku lädt mit") : s.batteryPower >= 50 ? tr("Akku entlädt mit") : tr("Hausakku");
        icon = ICON_BATTERY;
        break;
    }
    if (big == SOLAR_BIG_PV && rows)
      snprintf(buf, sizeof(buf), tr("Erzeugung jetzt · %u Anlagen"), d.plantTotal);
    else
      snprintf(buf, sizeof(buf), "%s", label);
    setVehicleText(buf);
    const bool producing = power >= 50;
    formatDecimal(buf, sizeof(buf), power / 1000.0f);
    lv_label_set_text(lblPower, buf);
    lv_obj_set_style_text_color(lblPower, live && producing ? t.text : t.muted, 0);
    setBigIcon(icon);
    lv_obj_set_style_text_opa(lblBolt, live && producing ? LV_OPA_COVER : LV_OPA_40, 0);
  } else if (!s.valid) {
    const bool starting = millis() < STALE_AFTER_MS;
    lv_label_set_text(lblIdleIcon, !v.wifiConnected ? ICON_WIFI_OFF : ICON_CLOUD_OFF);
    lv_label_set_text(lblIdleText, !v.wifiConnected ? tr("Kein WLAN") : starting ? tr("Verbinde …") : tr("Keine Daten"));
  } else {
    lv_label_set_text(lblIdleIcon, ICON_SUN);
    lv_label_set_text(lblIdleText, tr("Keine PV-Anlage"));
  }

  // Die Statuszeile meldet hier nur Störungen; dann weichen ihr Verlauf und Anlagen
  const bool trouble = !v.wifiConnected || v.stale;
  setVisible(lblStatus, trouble);
  if (trouble) {
    lv_color_t color;
    renderStatus(v, false, buf, sizeof(buf), color);
    lv_label_set_text(lblStatus, buf);
    lv_obj_set_style_text_color(lblStatus, color, 0);
  }
  setVisible(barBlock, data && midSel == SOLAR_MID_FLOW && s.hasGrid && renderFlow(s, live));
  setVisible(plantsBlock, rows);
  if (rows) renderPlants(d, v.solarPeaks);
  const bool hours = data && live && !rows && d.valid;
  setVisible(chartBlock, hours);
  if (hours) renderChart(v);

  // Kacheln nach Einstellung, ab Werk: heute bisher, was heute noch kommt, morgen. Was evcc nicht liefert,
  // entfällt – ebenso „REST HEUTE“, wenn heute nichts mehr kommt (#37).
  int n = 0;
  int shown = 0;
  for (uint8_t tile : v.solarTile) shown += tile != SOLAR_TILE_NONE;
  // Bei drei Kacheln bleibt wenig Breite: stößt ein Wert an den Rand, fällt seine Nachkommastelle weg
  const int tileRoom = (CONTENT_W - (LV_MAX(shown, 1) - 1) * TILE_GAP) / LV_MAX(shown, 1) - 14 - 10;
  // Beschriftungen erst sammeln: Passt eine nicht, bekommen alle die kleinere Schrift; reicht auch die nicht,
  // steht die Kurzform (shortLabel)
  const char* labels[3];
  const char* shortLabels[3];
  auto labelWidth = [](const char* text, const lv_font_t* font) {
    lv_point_t size;
    lv_text_get_size(&size, text, font, 0, 0, LV_COORD_MAX, LV_TEXT_FLAG_NONE);
    return (int)size.x;
  };
  auto addText = [&](const char* label, const char* value, const char* shortLabel = nullptr) {
    labels[n] = label;
    shortLabels[n] = shortLabel;
    lv_label_set_text(tileValue[n], value);
    n++;
  };
  auto addEnergy = [&](const char* label, float kwh) {
    formatTileEnergy(buf, sizeof(buf), kwh);
    lv_point_t size;
    lv_text_get_size(&size, buf, &font_24, 0, 0, LV_COORD_MAX, LV_TEXT_FLAG_NONE);
    if (size.x > tileRoom) snprintf(buf, sizeof(buf), "%d kWh", (int)lroundf(kwh));
    addText(label, buf);
  };
  auto addPower = [&](const char* label, float watts, const char* shortLabel = nullptr) {
    char num[16];
    formatDecimal(num, sizeof(num), watts / 1000.0f);
    snprintf(buf, sizeof(buf), "%s kW", num);
    addText(label, buf, shortLabel);
  };
  for (uint8_t tile : v.solarTile) {
    if (!data) break;
    switch (tile) {
      case SOLAR_TILE_TODAY:
        if (d.valid) addEnergy(tr("HEUTE"), d.today);
        break;
      case SOLAR_TILE_REST:
        if (s.showSolarRest(d.valid)) addEnergy(tr("REST HEUTE"), s.solarToday / 1000.0f);
        break;
      case SOLAR_TILE_TOMORROW:
        if (s.solarTomorrow >= 0) addEnergy(tr("MORGEN"), s.solarTomorrow / 1000.0f);
        break;
      case SOLAR_TILE_FORECAST:
        if (d.valid) addEnergy(tr("PROGNOSE"), d.forecastToday);
        break;
      case SOLAR_TILE_PV:
        addPower(tr("ERZEUGUNG"), LV_MAX(0.0f, s.pvPower));
        break;
      case SOLAR_TILE_SURPLUS:
        addPower(tr("ÜBERSCHUSS"), surplus(s), tr("ÜBRIG"));
        break;
      case SOLAR_TILE_HOME:
        addPower(tr("VERBRAUCH"), LV_MAX(0.0f, s.homePower));
        break;
      case SOLAR_TILE_GRID:
        if (s.hasGrid) addPower(s.gridPower > 0 ? tr("AUS NETZ") : tr("INS NETZ"), fabsf(s.gridPower));
        break;
      case SOLAR_TILE_BATTERY:
        if (s.batterySoc >= 0) {
          snprintf(buf, sizeof(buf), tr("%d %%"), (int)lroundf(s.batterySoc));
          addText(tr("AKKU"), buf);
        }
        break;
      case SOLAR_TILE_BATTERY_POWER:
        // Wie beim Netz sagt die Beschriftung die Richtung; in Ruhe steht nur „AKKU“
        if (s.batterySoc >= 0)
          addPower(s.batteryPower <= -50 ? tr("IN AKKU") : s.batteryPower >= 50 ? tr("AUS AKKU") : tr("AKKU"), fabsf(s.batteryPower));
        break;
      case SOLAR_TILE_PRICE:
        // So ausführlich, wie die Breite es zulässt; bei drei Kacheln ohne „/kWh“
        if (s.gridPrice.known) {
          using gridprice::Detail;
          for (Detail detail : {Detail::PerKwh, Detail::Unit, Detail::Rounded}) {
            gridprice::format(buf, sizeof(buf), s.gridPrice, detail, lang::decimal());
            if (labelWidth(buf, &font_24) <= tileRoom) break;
          }
          addText(tr("NETZPREIS"), buf, tr("PREIS"));
        }
        break;
    }
  }
  // Zur Breite zählen die Kacheln, die wirklich zu sehen sind
  const int labelRoom = (CONTENT_W - (LV_MAX(n, 1) - 1) * TILE_GAP) / LV_MAX(n, 1) - 14 - 10;
  bool smallLabels = false;
  for (int i = 0; i < n; i++) smallLabels |= labelWidth(labels[i], &font_18) > labelRoom;
  const lv_font_t* labelFont = smallLabels ? &font_16 : &font_18;
  for (int i = 0; i < n; i++) {
    const bool tooWide = shortLabels[i] && labelWidth(labels[i], labelFont) > labelRoom;
    lv_label_set_text(tileLabel[i], tooWide ? shortLabels[i] : labels[i]);
  }
  for (int i = 0; i < 3; i++) lv_obj_set_style_text_font(tileLabel[i], labelFont, 0);
  setVisible(tiles, n > 0);
  for (int i = 0; i < 3; i++) {
    setVisible(tile[i], i < n);
    lv_obj_set_style_text_color(tileValue[i], live ? t.text : t.muted, 0);
  }
}

static void renderLoadpointTiles(const UiView& v, bool live) {
  const EvccState& s = v.state;
  const bool session = s.charging || s.chargedEnergy > 0;
  const bool fixed = v.fixedSessionTiles;  // nur auf der Seite mit angeschlossenem Fahrzeug aufgerufen
  const auto fields = s.sessionTileFields;
  const bool started = s.charging || ((fields & EvccState::SessionEnergy) && s.chargedEnergy > 0) ||
                       ((fields & EvccState::SessionDuration) && s.chargeDuration > 0) ||
                       (fields & EvccState::SessionSolar);
  auto showSessionValue = [&](uint8_t field) { return !fixed || (live && started && (fields & field)); };
  int n = 0;
  for (uint8_t choice : v.loadpointTile) {
    if (!fixed && !session && choice != LP_TILE_SOC) continue;
    const char* label;
    char value[32] = "–";
    switch (choice) {
      case LP_TILE_ENERGY:
        label = s.heating ? tr("ENERGIE") : tr("GELADEN");
        if (showSessionValue(EvccState::SessionEnergy)) formatTileEnergy(value, sizeof(value), s.chargedEnergy / 1000.0f);
        break;
      case LP_TILE_DURATION:
        label = tr("DAUER");
        if (showSessionValue(EvccState::SessionDuration)) formatDuration(value, sizeof(value), s.chargeDuration);
        break;
      case LP_TILE_SOLAR:
        label = tr("Ø SONNE");
        if (showSessionValue(EvccState::SessionSolar))
          snprintf(value, sizeof(value), tr("%d %%"), (int)lroundf(s.sessionSolarPct));
        break;
      case LP_TILE_SOC:
        label = s.heating ? tr("TEMP.") : tr("AUTO-AKKU");
        if (v.pendingVehicle || s.vehicleSoc <= 0) break;
        if (s.heating) {
          char num[16];
          formatDecimal(num, sizeof(num), s.vehicleSoc);
          snprintf(value, sizeof(value), "%s °C", num);
        } else {
          snprintf(value, sizeof(value), tr("%d %%"), (int)lroundf(s.vehicleSoc));
        }
        break;
      default:
        continue;
    }
    lv_label_set_text(tileLabel[n], label);
    lv_label_set_text(tileValue[n], value);
    lv_obj_set_style_text_color(tileValue[n], live ? theme->text : theme->muted, 0);
    n++;
  }
  for (int i = 0; i < 3; i++) setVisible(tile[i], i < n);
  setVisible(tiles, n > 0);
}

static void formatCircuitValue(char (&actual)[16], char (&maximum)[16], float& ratio, bool hasValue, float value,
                               bool hasLimit, float limit, float scale) {
  strlcpy(actual, "-", sizeof(actual));
  strlcpy(maximum, "-", sizeof(maximum));
  if (hasValue) formatDecimal(actual, sizeof(actual), value / scale);
  if (hasLimit && limit > 0) formatDecimal(maximum, sizeof(maximum), limit / scale);
  ratio = hasValue && value >= 0 && hasLimit && limit > 0 ? value / limit : -1;
}

static int circuitTextWidth(const char* text) {
  lv_point_t size;
  lv_text_get_size(&size, text, &font_16, 0, 0, LV_COORD_MAX, LV_TEXT_FLAG_NONE);
  return size.x;
}

static void renderLoadManagement(const UiView& v, bool live) {
  const Theme& t = *theme;
  const bool trouble = !v.wifiConnected || v.stale;
  setVisible(rowVehicle, false);
  setVisible(contPower, false);
  setVisible(contIdle, false);
  setVisible(barBlock, false);
  setVisible(chartBlock, false);
  setVisible(plantsBlock, false);
  setVisible(tiles, false);
  lv_obj_remove_flag(btnVehicle, LV_OBJ_FLAG_CLICKABLE);

  const circuit::Order order(v.circuits);
  const size_t count = order.count();
  const bool overflow = v.circuits.total > count;
  const int rows = count + overflow;
  circuitModel.count = rows;
  circuitModel.rowHeight = font_18.line_height + 2 * CIRCUIT_TRACK_H + 3;
  circuitModel.live = live;
  circuitModel.actualWidth = circuitModel.maximumWidth = 0;
  circuitModel.unitGap = circuitTextWidth(" ");
  circuitModel.separatorWidth = circuitTextWidth("/") + 2 * circuitModel.unitGap;
  circuitModel.unitWidth = LV_MAX(circuitTextWidth("A"), circuitTextWidth("kW"));

  for (size_t i = 0; i < count; i++) {
    const circuit::OrderedCircuit entry = order.at(i);
    const circuit::State& state = v.circuits.values[entry.index];
    CircuitRow& row = circuitModel.rows[i];
    row.overflow = false;
    row.depth = entry.depth;
    strlcpy(row.name, state.title[0] ? state.title : state.name, sizeof(row.name));
    formatCircuitValue(row.actual[0], row.maximum[0], row.ratio[0], state.hasCurrent, state.current,
                       state.hasMaxCurrent, state.maxCurrent, 1);
    formatCircuitValue(row.actual[1], row.maximum[1], row.ratio[1], state.hasPower, state.power,
                       state.hasMaxPower, state.maxPower, 1000);
    for (int part = 0; part < 2; ++part) {
      circuitModel.actualWidth = LV_MAX(circuitModel.actualWidth, circuitTextWidth(row.actual[part]));
      circuitModel.maximumWidth = LV_MAX(circuitModel.maximumWidth, circuitTextWidth(row.maximum[part]));
    }
  }
  if (overflow) {
    CircuitRow& row = circuitModel.rows[count];
    row.overflow = true;
    row.depth = 0;
    snprintf(row.name, sizeof(row.name), tr("Weitere %u Stromkreise"), (unsigned)(v.circuits.total - count));
  }

  const int height = rows ? rows * circuitModel.rowHeight + (rows - 1) * CIRCUIT_ROW_GAP : 0;
  const int oldHeight = lv_obj_get_height(circuitsBlock);
  const int oldScroll = lv_obj_get_scroll_y(circuitsViewport);
  const int statusHeight = trouble && rows ? font_22.line_height + 4 : 0;
  lv_obj_set_height(circuitsViewport, 480 - MARGIN - (v.pageCount > 1 ? SOLAR_DOTS_RESERVE : 0) - HEADER_H -
                                         statusHeight);
  lv_obj_set_height(circuitsBlock, height);
  setVisible(circuitsViewport, rows > 0);
  if (rows && height < oldHeight) {
    lv_obj_update_layout(circuitsViewport);
    const int maxScroll = LV_MAX(0, height - lv_obj_get_content_height(circuitsViewport));
    lv_obj_scroll_to_y(circuitsViewport, LV_MAX(0, LV_MIN(oldScroll, maxScroll)), LV_ANIM_OFF);
  }
  if (rows) lv_obj_invalidate(circuitsBlock);

  setVisible(lblStatus, !rows || trouble);
  if (!rows || trouble) {
    char buf[64];
    lv_color_t color = t.muted;
    if (trouble && rows) {
      color = t.error;
      if (v.lastUpdate[0])
        snprintf(buf, sizeof(buf), tr("Werte veraltet · Stand %s"), v.lastUpdate);
      else
        snprintf(buf, sizeof(buf), "%s", tr("Werte veraltet"));
    } else if (trouble) {
      renderStatus(v, false, buf, sizeof(buf), color);
    } else {  // ohne eingerichtete Stromkreise fehlt das Feld in evcc ganz
      snprintf(buf, sizeof(buf), "%s", tr("Keine Stromkreise in evcc konfiguriert"));
    }
    lv_label_set_text(lblStatus, buf);
    lv_obj_set_style_text_color(lblStatus, color, 0);
  }
}

static const char* overviewStatusText(overview::Status status) {
  switch (status) {
    case overview::Status::Missing: return tr("Keine Daten");
    case overview::Status::Stale: return tr("Daten veraltet");
    case overview::Status::Unknown: return tr("Status unbekannt");
    case overview::Status::Off: return tr("Aus");
    case overview::Status::Disconnected: return tr("Nicht angesteckt");
    case overview::Status::Connected: return tr("Angesteckt");
    case overview::Status::Charging: return tr("Lädt");
    case overview::Status::Heating: return tr("Heizt");
  }
  return "";
}

static void renderOverview(const UiView& v) {
  constexpr int powerWidth = 144, inset = 16, gap = 12;
  constexpr int nameTop = 14, statusBottom = 13, statusGap = 8, cardGap = 14;
  const int nameHeight = 2 * lv_font_get_line_height(&font_26);
  const int cardHeight = nameTop + nameHeight + statusGap + lv_font_get_line_height(&font_22) + statusBottom;
  if (!overviewCaption) {
    overviewCaption = makeLabel(overviewBody, &font_22);
    lv_obj_align(overviewCaption, LV_ALIGN_TOP_MID, 0, 36);
  }
  lv_label_set_text(overviewCaption, tr("Leistung: zuletzt von evcc gemeldet"));
  lv_obj_set_style_text_color(overviewCaption, theme->muted, 0);
  for (int i = 0; i < overview::ROWS; ++i) {
    if (!overviewName[i]) {  // nur anlegen, wenn die Seite wirklich benutzt wird
      auto* card = makeBox(overviewBody);
      lv_obj_remove_flag(card, LV_OBJ_FLAG_CLICKABLE);
      lv_obj_set_size(card, CONTENT_W, cardHeight);
      lv_obj_align(card, LV_ALIGN_TOP_MID, 0, 76 + i * (cardHeight + cardGap));
      lv_obj_set_style_radius(card, 14, 0);
      lv_obj_set_style_bg_opa(card, LV_OPA_COVER, 0);
      overviewName[i] = makeLabel(card, &font_26);
      lv_obj_set_width(overviewName[i], CONTENT_W - 2 * inset - powerWidth - gap);
      lv_obj_set_style_max_height(overviewName[i], nameHeight, 0);
      lv_label_set_long_mode(overviewName[i], LV_LABEL_LONG_DOT);
      lv_obj_align(overviewName[i], LV_ALIGN_TOP_LEFT, inset, nameTop);
      overviewStatus[i] = makeLabel(card, &font_22);
      lv_obj_align(overviewStatus[i], LV_ALIGN_BOTTOM_LEFT, inset, -statusBottom);
      overviewPower[i] = makeLabel(card, &font_32);
      lv_obj_set_width(overviewPower[i], powerWidth);
      lv_obj_set_style_text_align(overviewPower[i], LV_TEXT_ALIGN_RIGHT, 0);
      lv_label_set_long_mode(overviewPower[i], LV_LABEL_LONG_DOT);
      lv_obj_align(overviewPower[i], LV_ALIGN_RIGHT_MID, -inset, 0);
    }
    const auto& row = v.overviewRows[i];
    char name[32], power[24] = "–";
    snprintf(name, sizeof(name), tr("Ladepunkt %u"), row.number);
    lv_label_set_text(overviewName[i], row.title[0] ? row.title : name);
    lv_label_set_text(overviewStatus[i], overviewStatusText(row.status));
    const float magnitude = fabsf(row.watts);
    if (row.hasPower) {
      if (magnitude >= 1000) {
        char number[18];
        formatDecimal(number, sizeof(number), row.watts / 1000.0f);
        snprintf(power, sizeof(power), "%s kW", number);
      } else if (magnitude > 0 && magnitude < 1) {
        snprintf(power, sizeof(power), "%s", row.watts > 0 ? "<1 W" : ">-1 W");
      } else {
        snprintf(power, sizeof(power), "%d W", (int)lroundf(row.watts));
      }
    }
    lv_label_set_text(overviewPower[i], power);
    lv_obj_set_style_bg_color(lv_obj_get_parent(overviewName[i]), theme->box, 0);
    lv_obj_set_style_text_color(overviewName[i], theme->text, 0);
    lv_obj_set_style_text_color(overviewStatus[i], theme->muted, 0);
    lv_obj_set_style_text_color(overviewPower[i], row.hasPower ? theme->text : theme->muted, 0);
  }
}

void ui::render(const UiView& v) {
  const bool infoPreview = v.readOnly && v.firmwareInfoPreview && !v.solar && !v.overview && !v.loadManagement;
  if (infoPreview ? infoInput != nullptr : !v.firmwareInfo || (infoShade && !infoInput)) closeFirmwareInfo();
  const bool pageChanged = hasLastView && v.page != lastView.page;
  const bool viewChanged = pageChanged || v.solar != lastView.solar || v.overview != lastView.overview ||
                           v.loadManagement != lastView.loadManagement;
  if (v.loadManagement && (!hasLastView || !lastView.loadManagement))
    lv_obj_scroll_to_y(circuitsViewport, 0, LV_ANIM_OFF);
  if (pageChanged) slideIn(v.page > lastView.page ? 1 : -1, v.overview);
  if (viewChanged) modePress.active = false;
  if (v.readOnly != lastView.readOnly) closePicker();
  if (!canStop(v)) modePress.stopArmed = false;
  if (viewChanged) deco::land();  // die Bahn des Schlittens gilt nur für seine Seite
  lastView = v;
  hasLastView = true;
  const EvccState& s = v.state;
  const Theme& t = *theme;
  const bool live = s.valid && !v.stale;
  char buf[64];
  deco::setCharging(!v.solar && !v.overview && !v.loadManagement && live && s.connected && s.charging,
                    s.chargePower / 1000.0f);
  const bool rs = !v.overview && rsShown(v);
  const char* unit = rs ? tr("RS") : "kW";
  if (strcmp(lv_label_get_text(lblUnit), unit)) lv_label_set_text(lblUnit, unit);

  const bool shared = chargingSettingsShown(v);
  const bool limit = limitShown(v);
  if (pageChanged || v.solar || v.overview || v.loadManagement || (pickPage == Picker::Charging && !shared) ||
      (pickPage == Picker::Co2 && (!canEditCo2(v) || co2Before != s.co2Limit.value)) ||
      (pickPage == Picker::Price && (!canEditPrice(v) || !pricelimit::same(priceBefore, s.priceLimit))) ||
      (pickPage == Picker::Phases && !currentPhasePicker(v)) ||
      (pickPage == Picker::Plan && !currentPlanPicker(v)) ||
      (pickPage == Picker::Limit && (!canOpenLimit(v) || pickerEnergy == s.socBased)))
    closePicker();
  else if (pickPage != Picker::Closed)
    renderPicker();

  renderDots(v);
  setVisible(overviewBody, v.overview);
  setVisible(mid, !v.overview);
  lv_label_set_text(lblClock, v.clock);
  lv_label_set_text(lblIcons, !v.wifiConnected ? ICON_WIFI_OFF : v.stale && !v.overview ? ICON_ALERT : "");
  lv_obj_set_style_text_color(lblIcons, t.error, 0);

  if (v.overview) {
    closeAsk();
    setVisible(btnBattery, false);
    lv_obj_align_to(lblIcons, lblClock, LV_ALIGN_OUT_LEFT_BOTTOM, -10, 0);
    setTitle(v.readOnly ? tr("Ladepunkte (Vorschau)") : tr("Ladepunkte"), v.wifiConnected ? lblClock : lblIcons);
    renderOverview(v);
    return;
  }

  // Hauptwert: Ladeleistung, ohne Fahrzeug der Sonnenüberschuss
  const bool showPower = s.valid && s.connected;
  const bool house = showHouse(s);

  // Hausakku oben neben der Uhr, ohne Fahrzeug steht seine Leistung in der Kachel
  const bool battery = !v.loadManagement && s.valid && s.batterySoc >= 0;
  setVisible(btnBattery, battery);
  if (battery) renderBattery(v, live);
  lv_obj_align_to(lblIcons, battery ? btnBattery : lblClock, LV_ALIGN_OUT_LEFT_BOTTOM, -10, battery && boostable(v) ? -BOOST_PAD_V : 0);
  const bool icons = lv_label_get_text(lblIcons)[0];
  setTitle(v.solar ? "Solar" : v.loadManagement ? tr("Lastmanagement") : s.valid || s.missing ? s.title : "evcc",
           icons ? lblIcons : battery ? btnBattery : lblClock);

  if (v.solar) {
    renderSolar(v, live);
    return;
  }
  if (v.loadManagement) {
    renderLoadManagement(v, v.circuits.available && v.wifiConnected && !v.stale);
    return;
  }
  for (int i = 0; i < 3; i++) lv_obj_set_style_text_font(tileLabel[i], &font_18, 0);
  setVisible(chartBlock, false);
  setVisible(plantsBlock, false);
  setVisible(circuitsViewport, false);
  setVisible(lblStatus, true);

  // Fahrzeug mit Ladestand, solange es angesteckt ist; sind Fahrzeuge in evcc angelegt,
  // erscheint auch ohne erkanntes Auto "Gastfahrzeug", damit man es antippen und wechseln kann
  const bool canSelectVehicle =
      v.vehicleSwitch && showPower && !s.heating && (v.hasVehicles || s.vehicleName[0]);
  const bool vehicle = showPower && (s.vehicleSoc > 0 || s.vehicleTitle[0] || canSelectVehicle || v.pendingVehicle);
  if (canSelectVehicle)
    lv_obj_add_flag(btnVehicle, LV_OBJ_FLAG_CLICKABLE);
  else
    lv_obj_remove_flag(btnVehicle, LV_OBJ_FLAG_CLICKABLE);
  lv_obj_set_style_text_opa(lblVehicle, v.pendingVehicle ? LV_OPA_50 : LV_OPA_COVER, 0);
  const bool showLimitButton = shared || limit;
  const int limitW = showLimitButton ? renderLimitButton(v, shared) : 0;
  setVisible(btnLimit, showLimitButton);
  if (house) {
    snprintf(buf, sizeof(buf), ICON_PLUG " %s", tr("Kein Fahrzeug"));
    setVehicleText(buf, limitW);
  } else if (vehicle && s.heating) {
    // Wärmepumpe oder Heizstab: Temperatur mit einer Nachkommastelle wie in evcc, ohne Auto-Symbol
    char temp[16];
    formatDecimal(temp, sizeof(temp), s.vehicleSoc);
    if (s.vehicleSoc > 0)
      snprintf(buf, sizeof(buf), "%s%s%s °C", s.vehicleTitle[0] ? s.vehicleTitle : tr("Temperatur"),
               s.vehicleTitle[0] ? " · " : " ", temp);
    else
      snprintf(buf, sizeof(buf), "%s", s.vehicleTitle);
    setVehicleText(buf, limitW);
  } else if (vehicle) {
    const char* title = v.pendingVehicle        ? v.pendingVehicleTitle
                        : s.vehicleTitle[0]     ? s.vehicleTitle
                        : canSelectVehicle      ? tr("Gastfahrzeug")
                                                : "";
    int n = snprintf(buf, sizeof(buf), ICON_CAR "%s%s", title[0] ? " " : "", title);
    if (!v.pendingVehicle && s.vehicleSoc > 0) {
      n = append(buf, sizeof(buf), n, "%s", title[0] ? " · " : " ");
      n = append(buf, sizeof(buf), n, tr("%d %%"), (int)lroundf(s.vehicleSoc));
      // "82 % → 90 %", solange das Ziel nicht schon daneben auf der Taste steht
      const int target = v.pendingLimit >= 0 ? 0 : hints::targetSoc(s.vehicleSoc, s.limitSoc, s.vehicleLimitSoc);
      const bool onButton = showLimitButton && !shared && s.socBased && target == (int)lroundf(s.limitSoc);
      if (target && !onButton) {
        const int before = n;
        n = append(buf, sizeof(buf), n, " → ");
        append(buf, sizeof(buf), n, tr("%d %%"), target);
        // Lange Namen: lieber das Ziel weglassen als den Ladestand abschneiden
        lv_point_t size;
        lv_text_get_size(&size, buf, &font_22, 0, 0, LV_COORD_MAX, LV_TEXT_FLAG_NONE);
        if (size.x > CONTENT_W - 24 - limitW) buf[before] = 0;
      }
    }
    setVehicleText(buf, limitW);
  }
  setVisible(btnVehicle, house || vehicle);
  setVisible(rowVehicle, house || vehicle || showLimitButton);
  setVisible(contPower, showPower || house);
  setVisible(contIdle, !showPower && !house);
  if (showPower) {
    formatDecimal(buf, sizeof(buf), s.chargePower / (rs ? RS_W : 1000.0f));
    lv_label_set_text(lblPower, buf);
    lv_obj_set_style_text_color(lblPower, live && s.charging ? t.text : t.muted, 0);
    setBigIcon(ICON_BOLT);
    lv_obj_set_style_text_opa(lblBolt, live && s.charging ? LV_OPA_COVER : LV_OPA_TRANSP, 0);
  } else if (house) {
    formatDecimal(buf, sizeof(buf), surplus(s) / 1000.0f);
    lv_label_set_text(lblPower, buf);
    const bool enough = surplus(s) >= LV_MAX(s.minChargePower, 1.0f);
    lv_obj_set_style_text_color(lblPower, live && enough ? t.text : t.muted, 0);
    setBigIcon(ICON_SUN);
    lv_obj_set_style_text_opa(lblBolt, live && enough ? LV_OPA_COVER : LV_OPA_40, 0);
  } else if (s.missing) {
    lv_label_set_text(lblIdleIcon, ICON_ALERT);
    lv_label_set_text(lblIdleText, tr("Nicht gefunden"));
  } else if (!s.valid) {
    const bool starting = millis() < STALE_AFTER_MS;
    lv_label_set_text(lblIdleIcon, !v.wifiConnected ? ICON_WIFI_OFF : ICON_CLOUD_OFF);
    lv_label_set_text(lblIdleText, !v.wifiConnected ? tr("Kein WLAN") : starting ? tr("Verbinde …") : tr("Keine Daten"));
  } else {
    lv_label_set_text(lblIdleIcon, ICON_PLUG);
    lv_label_set_text(lblIdleText, tr("Kein Fahrzeug"));
  }

  lv_color_t statusColor;
  renderStatus(v, house, buf, sizeof(buf), statusColor);
  if (rs && lv_color_eq(statusColor, t.muted))  // eine Warnung geht vor
    snprintf(buf, sizeof(buf), tr("Lädt mit %d Rentierstärken"), (int)lroundf(s.chargePower / RS_W));
  lv_label_set_text(lblStatus, buf);
  lv_obj_set_style_text_color(lblStatus, statusColor, 0);

  // Energiebalken wie in evcc, auch angesteckt ohne Laden (Ladelimit, Warten auf Überschuss);
  // ohne Netzleistung nur beim Laden mit dem Sonnenanteil der Ladeleistung
  const bool chargeBar = showPower && (s.hasGrid ? s.pvPower >= 0 : s.charging && s.greenShare >= 0);
  setVisible(barBlock, ((house && s.hasGrid) || chargeBar) && renderFlow(s, live));

  // Kacheln: Werte der laufenden bzw. letzten Sitzung, ohne Fahrzeug Haus, Akku und Prognose
  if (house) {
    setVisible(tiles, true);
    renderHouseTiles(s, live);
  } else if (showPower) {
    renderLoadpointTiles(v, live);
  } else {
    setVisible(tiles, false);
  }
  if (house || showPower) fitTileLabels();

  lv_label_set_text(segSub[1], s.heating ? tr("heizt immer") : tr(SEG_SUB[1]));
  // Beim Stoppen bleibt der zuletzt abgefragte Modus aktiv, bis evcc „off“ meldet.
  const bool pending = v.pendingMode != ChargeMode::None && v.pendingMode != ChargeMode::Off;
  renderSegments(pending ? v.pendingMode : s.mode, pending);
  if (infoPreview && !infoShade && lv_screen_active() == scrMain && pickPage == Picker::Closed && !askOpen())
    showFirmwareInfo(nullptr);
}

void ui::setNight(bool value) {
  if (value == night) return;
  closeFirmwareInfo();
  night = value;
  theme = night ? &DARK : &LIGHT;
  deco::setNight(night);
  applyTheme();
  if (hasLastView) render(lastView);
}

void ui::setDeco(bool on) {
  if (!on) closeAsk();
  if (on == deco::enabled()) return;
  deco::setEnabled(on);
  if (hasLastView) render(lastView);
}

void ui::setAwake(bool awake) {
  if (!awake) closeFirmwareInfo();
  if (!awake && touchPin) {
    touchPin->lock();
    closePin();
  }
  deco::setAwake(awake);
}

void ui::chargeStarted() {
  const UiView& v = lastView;
  if (!deco::enabled() || !hasLastView || v.solar || v.overview || v.loadManagement || !v.state.valid || v.stale ||
      !v.state.charging)
    return;
  deco::fly(sleighLane());
}

bool ui::askDeco() {
  if (touchPin && !touchPin->allows(lv_tick_get())) return false;
  if (!deco::enabled() || !hasLastView || lastView.overview || lv_screen_active() != scrMain || pickPage != Picker::Closed || infoShade) return false;
  modePress.active = false;
  lv_obj_update_layout(scrMain);
  if (!askNatural) askNatural = lv_obj_get_height(askCard);  // Text und Schrift ändern sich bis zum Neustart nicht
  placeAsk();
  lv_obj_set_style_opa(lblStatus, LV_OPA_TRANSP, 0);  // stünde sonst angeschnitten über der Karte
  lv_obj_remove_flag(ask, LV_OBJ_FLAG_HIDDEN);
  lv_timer_reset(askTimer);
  lv_timer_resume(askTimer);
  return true;
}

void ui::closeDecoAsk() { closeAsk(); }

bool ui::decoAskOpen() { return askOpen(); }

void ui::onDecoAnswer(DecoCallback cb) { decoCb = cb; }

void ui::begin(ModeCallback onMode, Callback onSettingsRequested, SwipeCallback onSwipe, Callback onBoost,
               Callback onVehicle, LimitCallback onLimit, Co2Callback onCo2, PhasesCallback onPhases, PriceCallback onPrice, PlanCallback onPlan) {
  limitCb = onLimit;
  co2Cb = onCo2;
  phasesCb = onPhases;
  priceCb = onPrice;
  planCb = onPlan;
  modeCb = onMode;
  boostCb = onBoost;
  vehicleCb = onVehicle;
  settingsCb = onSettingsRequested;
  swipeCb = onSwipe;
  buildMain();
  buildPicker();
  buildAsk();
  buildMessage();
  applyTheme();
  render(UiView());
  lv_screen_load(scrMain);
}

void ui::showMessage(const char* icon, const char* title, const char* text) {
  closePin();
  closePicker();
  closeAsk();
  modePress.active = false;
  lv_label_set_text(lblMsgIcon, icon);
  lv_label_set_text(lblMsgTitle, title);
  lv_label_set_text(lblMsgText, text);
  if (lv_screen_active() != scrMsg) lv_screen_load(scrMsg);
}

void ui::showLimitPicker(bool show) {
  if (show && (!touchPin || touchPin->allows(lv_tick_get())))
    openPicker(Picker::Limit);
  else
    closePicker();
}

void ui::onMessageTap(Callback cb) { messageTapCb = cb; }

void ui::showMain() {
  closePin();
  if (lv_screen_active() != scrMain) lv_screen_load(scrMain);
}

void ui::setTouchPin(touchpin::Gate* gate) {
  touchPin = gate;
  pinGeneration = gate ? gate->generation() : 0;
}

bool ui::pinDialogOpen() { return pinPage != PinPage::Closed; }

void ui::updateTouchPin() {
  if (!touchPin) return;
  const uint32_t now = lv_tick_get();
  touchPin->expire(now);
  if (pinDialogOpen() && (now - pinInputAt >= touchpin::IdleMs ||
                          (pinPage == PinPage::Disable && !touchPin->allows(now)))) closePin();
  if (pinGeneration != touchPin->generation()) {
    pinGeneration = touchPin->generation();
    modePress.active = false;
    closePicker();
    closeAsk();
  }
}
