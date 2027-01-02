#include "eth2ro_link.h"
#include <cassert>

int main() {
  using namespace eth2ro;
  Link link;
  assert(!Link::ready(link.snapshot()));
  link.address(true);  // ignore a delayed DHCP event when physically down
  assert(!Link::ready(link.snapshot()));
  link.carrier(true);
  assert(!Link::ready(link.snapshot()));
  link.address(true);
  const auto first = link.snapshot();
  assert(Link::ready(first) && link.accepts(first));
  link.address(true);  // lease renewal is not a reconnect
  assert(link.snapshot() == first);
  link.carrier(false);
  assert(!Link::ready(link.snapshot()) && !link.accepts(first));
  link.carrier(true);
  assert(!Link::ready(link.snapshot()));
  link.address(true);
  const auto recovered = link.snapshot();
  assert(Link::ready(recovered) && recovered != first);
  assert(!link.accepts(first) && link.accepts(recovered));
  link.address(false);
  assert(!link.accepts(recovered));
  link.address(true);
  assert(!link.accepts(recovered));
}
