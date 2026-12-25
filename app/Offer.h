#pragma once

// Offer to connect once each time a device is plugged in. One that already knows this Mac joins
// by itself within a few seconds, so give it time first.
struct Offer {
  double since = 0;
  bool made = false;
  bool due(bool plugged, bool connected, bool knowsDevice, double now) {
    if (!plugged) { since = 0; made = false; return false; }
    if (!since) since = now;
    if (connected) made = true;
    if (made || now-since<(knowsDevice ? 15 : 1)) return false;
    return made = true;
  }
};

// The one in use first, then those the device knows and can reach, then the rest. No repeats.
static NSArray<NSString *> *networkChoices(NSString *current, NSArray *device, NSArray *mac) {
  NSMutableOrderedSet *all = [NSMutableOrderedSet orderedSet];
  if (current.length) [all addObject:current];
  [all addObjectsFromArray:device];
  [all addObjectsFromArray:mac];
  return all.array;
}
