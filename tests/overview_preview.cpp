#include <cassert>
#include <cstring>
#include "preview.h"
#include "ui.h"

int main() {
  using preview::OverviewScene;
  const auto demo = preview::overviewScene("overview");
  const auto missing = preview::overviewScene("overviewmissing");
  assert(demo != OverviewScene::None && missing != OverviewScene::None && demo != missing);
  assert(preview::overviewScene("overview-missing") == OverviewScene::None);
  assert(preview::overviewScene("") == OverviewScene::None);
  assert(preview::overviewScene("pvlive") == OverviewScene::None);

  UiView view;
  assert(preview::renderOverview(demo, view));
  assert(view.overview && view.readOnly && !view.solar && view.pageCount == 1 && view.page == 0);
  assert(strcmp(view.overviewRows[0].title, view.overviewRows[1].title) != 0);
  assert(view.overviewRows[0].status == overview::Status::Charging);
  assert(view.overviewRows[0].hasPower && view.overviewRows[0].watts == 7200);
  assert(view.overviewRows[1].status == overview::Status::Connected);
  assert(view.overviewRows[1].hasPower && view.overviewRows[1].watts == 0);
  assert(preview::renderOverview(missing, view));
  assert(view.overviewRows[0].status == overview::Status::Stale && !view.overviewRows[0].hasPower);
  assert(view.overviewRows[1].status == overview::Status::Connected && !view.overviewRows[1].hasPower);

  // Deliberately wrap millis() to zero at the deadline.
  const uint32_t start = uint32_t(0) - PREVIEW_DURATION_MS;
  preview::Session session;
  assert(!session.active(start) && !session.expired(start));
  session.begin(start, demo);
  assert(session.active(UINT32_MAX) && session.overview(UINT32_MAX) == demo);
  assert(!session.active(0) && session.expired(0) && session.overview(0) == OverviewScene::None);
  session.end();
  assert(!session.expired(0));

  session.begin(1, demo);
  session.begin(2, missing);
  assert(session.overview(2) == missing);
  session.begin(3, OverviewScene::None);  // switching to an ordinary preview clears the fixture
  assert(session.active(3) && session.overview(3) == OverviewScene::None);
  session.begin(4, demo);
  session.end();
  assert(!session.active(4) && session.overview(4) == OverviewScene::None);
  UiView live;
  assert(!preview::renderOverview(session.overview(4), live) && !live.overview && !live.readOnly);
}
