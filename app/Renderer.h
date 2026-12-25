// Mac adapter for the Slate display list. Only data crosses into LVGL.
#pragma once
#include <lvgl.h>

static NSDictionary *pages;
static NSString *activePage;
static NSMutableSet<NSString *> *flags;
static NSMutableArray *lineStorage, *liveLabels;
static NSInteger remaining = 1500;
static NSTimeInterval deadline;
static NSString *lastClock;
static NSData *currentLayout;
static NSMutableDictionary *sessionFlags;
#include "Inbox.h"
static void (^buttonPressed)(NSString *name); // a send: button, here or on the device

static const lv_font_t *typeface(int n) {
  switch(n) {
    case 14: return &lv_font_montserrat_14;
    case 18: return &lv_font_montserrat_18;
    case 20: return &lv_font_montserrat_20;
    case 24: return &lv_font_montserrat_24;
    case 32: return &lv_font_montserrat_32;
    case 40: return &lv_font_montserrat_40;
    case 48: return &lv_font_montserrat_48;
    default: return nullptr;
  }
}
static lv_color_t rgb(NSString *hex) {
  return lv_color_hex((uint32_t)strtoul(hex.UTF8String + 1, nullptr, 16));
}
static NSTimeInterval nowSeconds() { return NSProcessInfo.processInfo.systemUptime; }

static void tickLayout() {
  if (deadline) {
    remaining = MAX(0,(NSInteger)ceil(deadline-nowSeconds()));
    if (!remaining) deadline = 0;
  }
  NSDate *now = NSDate.date;
  NSString *stamp = [NSString stringWithFormat:@"%ld/%ld/%d",
    (long)(now.timeIntervalSince1970/60), (long)remaining, deadline!=0];
  if ([stamp isEqual:lastClock]) return;
  lastClock = stamp;
  NSDateFormatter *fmt = [NSDateFormatter new];
  fmt.locale = [NSLocale localeWithLocaleIdentifier:@"en_US_POSIX"];
  fmt.dateFormat = @"HH:mm";
  NSString *clockText = [fmt stringFromDate:now];
  fmt.dateFormat = @"EEE, MMM d";
  NSDictionary *tokens = @{
    @"{total}":[NSString stringWithFormat:@"%lu",captures.count],
    @"{clock}":clockText, @"{date}":[fmt stringFromDate:now],
    @"{timer}":[NSString stringWithFormat:@"%02ld:%02ld",(long)remaining/60,(long)remaining%60],
    @"{play}":deadline ? @LV_SYMBOL_PAUSE : @LV_SYMBOL_PLAY,
    @"{pause}":@LV_SYMBOL_PAUSE, @"{reset}":@LV_SYMBOL_REFRESH,
    @"{check}":@LV_SYMBOL_OK, @"{arrow}":@LV_SYMBOL_RIGHT,
    @"{back}":@LV_SYMBOL_LEFT, @"{close}":@LV_SYMBOL_CLOSE
  };
  for (NSArray *pair in liveLabels) {
    NSString *value = pair[1];
    for (NSString *token in tokens)
      value = [value stringByReplacingOccurrencesOfString:token withString:tokens[token]];
    // Insert captures after token expansion so typed placeholders stay literal.
    if ([value hasPrefix:@"{capture"]) value = captureText([[value substringFromIndex:8] integerValue]);
    lv_label_set_text((lv_obj_t *)[pair[0] pointerValue],value.UTF8String);
  }
}

static void drawLayout() {
  lv_obj_t *root = lv_screen_active();
  lv_obj_clean(root);
  lv_obj_remove_style_all(root);
  lv_obj_remove_flag(root,LV_OBJ_FLAG_SCROLLABLE);
  lineStorage = [NSMutableArray array];
  liveLabels = [NSMutableArray array];
  NSDictionary *page = pages[activePage];
  lv_obj_set_style_bg_color(root,rgb(page[@"bg"]),0);
  lv_obj_set_style_bg_opa(root,LV_OPA_COVER,0);
  for (NSDictionary *item in page[@"items"]) {
    NSString *type = item[@"type"], *when = item[@"when"];
    if ([type isEqual:@"hit"]) continue;
    if (!visibleItem(when)) continue;
    lv_color_t color = rgb(item[@"color"]);
    lv_obj_t *obj;
    if ([type isEqual:@"line"]) {
      NSArray *points = item[@"points"];
      NSMutableData *data = [NSMutableData dataWithLength:points.count*sizeof(lv_point_precise_t)];
      [lineStorage addObject:data]; // LVGL keeps the point array by reference.
      auto *p = (lv_point_precise_t *)data.mutableBytes;
      for (NSArray *xy in points) { p->x=[xy[0] intValue]; p->y=[xy[1] intValue]; ++p; }
      obj = lv_line_create(root);
      lv_line_set_points(obj,(const lv_point_precise_t *)data.bytes,points.count);
      lv_obj_set_style_line_color(obj,color,0);
      lv_obj_set_style_line_width(obj,[item[@"weight"] intValue],0);
      lv_obj_set_style_line_rounded(obj,true,0);
    } else if ([type isEqual:@"text"]) {
      obj = lv_label_create(root);
      lv_obj_set_style_text_font(obj,typeface([item[@"size"] intValue]),0);
      lv_obj_set_style_text_color(obj,color,0);
      NSString *align = item[@"align"];
      lv_obj_set_style_text_align(obj,[align isEqual:@"center"] ? LV_TEXT_ALIGN_CENTER :
        [align isEqual:@"right"] ? LV_TEXT_ALIGN_RIGHT : LV_TEXT_ALIGN_LEFT,0);
      lv_label_set_long_mode(obj,[item[@"value"] hasPrefix:@"{capture"] ? LV_LABEL_LONG_MODE_SCROLL_CIRCULAR : LV_LABEL_LONG_MODE_DOTS);
      [liveLabels addObject:@[[NSValue valueWithPointer:obj],item[@"value"]]];
    } else {
      obj = lv_obj_create(root);
      lv_obj_remove_style_all(obj);
      lv_obj_set_style_bg_color(obj,color,0);
      lv_obj_set_style_bg_opa(obj,LV_OPA_COVER,0);
      lv_obj_set_style_radius(obj,[item[@"r"] intValue],0);
    }
    lv_obj_set_pos(obj,[item[@"x"] intValue],[item[@"y"] intValue]);
    lv_obj_set_size(obj,[item[@"w"] intValue],[item[@"h"] intValue]);
  }
  lastClock = nil;
  tickLayout();
  lv_obj_invalidate(root);
}

static bool validColor(id s) {
  return [s isKindOfClass:NSString.class] && [s length]==7 && [s hasPrefix:@"#"];
}
static bool renderLayout(NSData *json, bool portrait) {
  if (!json.length || json.length > 512*1024) return false;
  id doc = [NSJSONSerialization JSONObjectWithData:json options:0 error:nil];
  if (![doc isKindOfClass:NSDictionary.class] || ![doc[@"version"] isEqual:@1]) return false;
  NSDictionary *layout = doc[portrait ? @"portrait" : @"landscape"];
  if (![layout isKindOfClass:NSDictionary.class] || !layout[@"home"] || layout.count>12) return false;
  for (id page in layout.allValues) {
    if (![page isKindOfClass:NSDictionary.class] || !validColor(page[@"bg"]) ||
        ![page[@"items"] isKindOfClass:NSArray.class] || [page[@"items"] count]>180) return false;
    for (id item in page[@"items"]) {
      if (![item isKindOfClass:NSDictionary.class]) return false;
      for (NSString *key in @[@"x",@"y",@"w",@"h"])
        if (![item[key] isKindOfClass:NSNumber.class] || [item[key] intValue]<0 || [item[key] intValue]>800) return false;
      NSString *type = item[@"type"];
      if ([type isEqual:@"hit"]) {
        if (![item[@"action"] isKindOfClass:NSString.class]) return false;
        continue;
      }
      if (!validColor(item[@"color"]) || (item[@"when"] && ![item[@"when"] isKindOfClass:NSString.class])) return false;
      if ([type isEqual:@"text"]) {
        if (![item[@"value"] isKindOfClass:NSString.class] || ![item[@"size"] isKindOfClass:NSNumber.class] ||
            !typeface([item[@"size"] intValue])) return false;
      } else if ([type isEqual:@"line"]) {
        if (![item[@"weight"] isKindOfClass:NSNumber.class] || ![item[@"points"] isKindOfClass:NSArray.class] ||
            [item[@"points"] count]<2 || [item[@"points"] count]>128) return false;
        for (id xy in item[@"points"]) if (![xy isKindOfClass:NSArray.class] || [xy count]!=2 ||
          ![xy[0] isKindOfClass:NSNumber.class] || ![xy[1] isKindOfClass:NSNumber.class]) return false;
      } else if (![type isEqual:@"box"] || ![item[@"r"] isKindOfClass:NSNumber.class]) return false;
    }
  }
  if (![currentLayout isEqual:json] || !layout[activePage]) {
    activePage = @"home";
    if (!sessionFlags) sessionFlags = [NSMutableDictionary dictionary];
    if (!sessionFlags[json]) {
      if (sessionFlags.count >= 10) [sessionFlags removeObjectForKey:sessionFlags.allKeys.firstObject];
      sessionFlags[json] = [NSMutableSet set];
    }
    flags = sessionFlags[json];
  }
  pages = layout;
  currentLayout = json;
  drawLayout();
  return true;
}
static void clickLayout(int x, int y) {
  for (NSDictionary *item in [pages[activePage][@"items"] reverseObjectEnumerator]) {
    NSString *action = item[@"action"];
    if (!action || !visibleItem(item[@"when"]) || !NSPointInRect(NSMakePoint(x,y),NSMakeRect([item[@"x"] intValue],
        [item[@"y"] intValue],[item[@"w"] intValue],[item[@"h"] intValue]))) continue;
    tickLayout();
    NSString *key = [action componentsSeparatedByString:@":"].lastObject;
    NSUInteger note = [action containsString:@":"] ? noteIndex(key) : NSNotFound;
    if ([action hasPrefix:@"send:"]) { [flags addObject:key]; if (buttonPressed) buttonPressed(key); }
    else if ([action isEqual:@"reset"]) { deadline=0; remaining=1500; }
    else if ([action isEqual:@"timer"]) {
      if (!remaining) remaining=1500;
      deadline = deadline ? 0 : nowSeconds()+remaining;
    } else if ([action hasPrefix:@"go:"] && pages[key]) {
      if (note!=NSNotFound && !setNow(note)) NSBeep();
      activePage=key;
    } else if (note!=NSNotFound) {
      // Show the tick only once the note itself is saved.
      bool done = [action hasPrefix:@"set:"] || ([action hasPrefix:@"toggle:"] && ![flags containsObject:key]);
      if (!setDone(note,done)) NSBeep();
      else if (done) [flags addObject:key];
      else [flags removeObject:key];
    }
    else if ([action hasPrefix:@"clear:"] || ([action hasPrefix:@"toggle:"] && [flags containsObject:key]))
      [flags removeObject:key];
    else if ([action hasPrefix:@"set:"] || [action hasPrefix:@"toggle:"]) [flags addObject:key];
    else inboxAction(action);
    drawLayout();
    return;
  }
}
