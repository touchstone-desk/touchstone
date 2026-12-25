#pragma once

// Turn a compiled design into the small display list the device draws. No code is sent.
static NSData *encodeDesign(NSData *json, NSString **problem) {
  if (!json) return [NSData dataWithBytes:"\0" length:1]; // the built-in dashboard
  NSDictionary *pages = [NSJSONSerialization JSONObjectWithData:json options:0 error:nil][@"landscape"];
  __block NSString *wrong = nil;
  if (![pages isKindOfClass:NSDictionary.class] || !pages[@"home"] || pages.count>12) wrong = @"A design needs a home page and at most 12 pages.";
  NSMutableData *out = [NSMutableData data];
  auto number = ^(uint32_t value, int bytes) { [out appendBytes:&value length:bytes]; }; // little endian, as is this Mac
  auto string = ^(NSString *value) {
    NSData *text = [value ?: @"" dataUsingEncoding:NSASCIIStringEncoding];
    if (!text) { wrong = @"Text must use plain characters."; return; }
    [out appendData:text];
    number(0,1);
  };
  auto color = ^uint32_t(NSString *hex) { return hex ? (uint32_t)strtoul(hex.UTF8String+1,nullptr,16) : 0; };
  number((uint32_t)pages.count,1);
  NSUInteger points = 0;
  for (NSString *name in [pages.allKeys sortedArrayUsingSelector:@selector(compare:)]) {
    if (wrong) break;
    NSArray *items = pages[name][@"items"];
    if (items.count>180) wrong = @"A page can hold 180 elements.";
    string(name);
    number(color(pages[name][@"bg"]),4);
    number((uint32_t)items.count,1);
    for (NSDictionary *item in items) {
      number((uint32_t)[@[@"box",@"text",@"line",@"hit"] indexOfObject:item[@"type"]],1);
      for (NSString *side in @[@"x",@"y",@"w",@"h"]) number([item[side] unsignedIntValue],2);
      number(color(item[@"color"]),4);
      number([item[@"size"] ?: item[@"weight"] ?: item[@"r"] ?: @0 unsignedIntValue],2);
      number((uint32_t)[@[@"left",@"center",@"right"] indexOfObject:item[@"align"] ?: @"left"],1);
      string(item[@"value"] ?: item[@"action"]);
      string(item[@"when"]);
      NSArray *line = item[@"points"];
      points += line.count;
      number((uint32_t)line.count,1);
      for (NSArray *point in line) { number([point[0] unsignedIntValue],2); number([point[1] unsignedIntValue],2); }
    }
  }
  if (!wrong && (points>16384 || out.length+16>256*1024)) wrong = @"This design is too large for the device.";
  if (wrong) { if (problem) *problem = wrong; return nil; }
  return out;
}

static NSData *requestDesign(NSData *body, NSURL *folder) {
  NSMutableData *data = [[[NSUUID.UUID.UUIDString stringByReplacingOccurrencesOfString:@"-" withString:@""].lowercaseString
    substringToIndex:16] dataUsingEncoding:NSASCIIStringEncoding].mutableCopy;
  [data appendData:body];
  return [data writeToURL:[folder URLByAppendingPathComponent:@"layout.request"] atomically:YES] ? data : nil;
}
static NSData *savedDesign(NSURL *folder, NSString *name) {
  return [NSData dataWithContentsOfURL:[folder URLByAppendingPathComponent:name]];
}

// Send and wait for the device to say it is showing it.
static NSString *publishDesign(NSData *json, NSURL *folder, NSTimeInterval patience) {
  NSString *problem = nil;
  NSData *body = encodeDesign(json,&problem);
  if (!body) return problem;
  if (!pairKey(folder,false)) return @"Connect your Touchstone first.";
  NSData *request = requestDesign(body,folder);
  if (!request) return @"Couldn’t save the design on this Mac.";
  NSData *token = [request subdataWithRange:NSMakeRange(0,16)];
  NSDate *limit = [NSDate dateWithTimeIntervalSinceNow:patience];
  while (limit.timeIntervalSinceNow>0) {
    if ([savedDesign(folder,@"layout.applied") isEqual:request]) return json ? @"Showing on your Touchstone" : @"Dashboard restored on your Touchstone";
    if ([savedDesign(folder,@"layout.rejected") isEqual:token]) return @"The device could not draw this design.";
    if (![savedDesign(folder,@"layout.request") isEqual:request]) return @"Replaced by a newer design.";
    [NSThread sleepForTimeInterval:.1];
  }
  return @"Queued. It will appear when your Touchstone reconnects.";
}

// Keep notes current, but only while the device shows this same version of this same design.
static NSString *liveMark(NSData *body) {
  NSString *text = [[NSString alloc] initWithData:body ?: NSData.data encoding:NSISOLatin1StringEncoding];
  NSRange mark = [text rangeOfString:@"toggle:design-[0-9a-f]{8}(?=\\x00)" options:NSRegularExpressionSearch];
  return mark.location==NSNotFound ? nil : [text substringWithRange:mark];
}
static bool refreshDevice(NSData *json, NSURL *folder) {
  NSData *body = encodeDesign(json,nil), *current = savedDesign(folder,@"layout.request");
  if (!body || current.length<17) return false;
  current = [current subdataWithRange:NSMakeRange(16,current.length-16)];
  NSString *mark = liveMark(body);
  if (!mark || ![mark isEqual:liveMark(current)] || [current isEqual:body]) return false;
  return requestDesign(body,folder)!=nil;
}
