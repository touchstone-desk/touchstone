#pragma once

// A single local inbox, newest first. Tests supply a temporary directory.
static NSURL *inboxFile;
static NSArray<NSDictionary *> *captures = @[];
static NSUInteger inboxOffset;
static bool showingInbox;
// Called after a saved change. Closing a note leaves time to undo it.
static void (^inboxChanged)(bool closing);

static bool loadInbox(NSURL *file) {
  inboxFile = file;
  if (![NSFileManager.defaultManager fileExistsAtPath:file.path]) return true;
  NSData *data = [NSData dataWithContentsOfURL:file];
  id rows = data ? [NSJSONSerialization JSONObjectWithData:data options:0 error:nil] : nil;
  if (![rows isKindOfClass:NSArray.class]) return false;
  for (id row in rows) {
    if (![row isKindOfClass:NSDictionary.class] || ![row[@"text"] isKindOfClass:NSString.class] ||
        ![row[@"done"] isKindOfClass:NSNumber.class]) return false;
  }
  captures = rows;
  showingInbox = captures.count > 0;
  return true;
}

static bool saveInbox(NSArray *rows) {
  if (!inboxFile) return false;
  NSData *data = [NSJSONSerialization dataWithJSONObject:rows options:0 error:nil];
  if (![data writeToURL:inboxFile options:NSDataWritingAtomic error:nil]) return false;
  captures = rows;
  return true;
}

// Number any new rows, oldest first.
static NSArray *numbered(NSArray *rows) {
  NSInteger next = 0;
  for (NSDictionary *row in rows) if ([row[@"n"] isKindOfClass:NSNumber.class]) next = MAX(next,[row[@"n"] integerValue]+1);
  NSMutableArray *out = [rows mutableCopy];
  for (NSUInteger i=out.count;i-->0;) if (![out[i][@"n"] isKindOfClass:NSNumber.class]) {
    NSMutableDictionary *row = [out[i] mutableCopy];
    row[@"n"] = @(next++);
    out[i] = row;
  }
  return out;
}
static bool editNotes(NSArray *rows, bool closing) {
  if (!saveInbox(numbered(rows))) return false;
  if (inboxChanged) inboxChanged(closing);
  return true;
}
static bool setDone(NSUInteger index, bool done) {
  NSMutableArray *rows = [captures mutableCopy];
  NSMutableDictionary *row = [rows[index] mutableCopy];
  row[@"done"] = @(done);
  rows[index] = row;
  return editNotes(rows,true);
}
// Only one note is the thing being done now.
static bool setNow(NSUInteger index) {
  NSMutableArray *rows = [NSMutableArray array];
  for (NSUInteger i=0; i<captures.count; i++) {
    NSMutableDictionary *row = [captures[i] mutableCopy];
    [row removeObjectForKey:@"now"];
    if (i==index) row[@"now"] = @YES;
    [rows addObject:row];
  }
  return editNotes(rows,false);
}
// Layouts name a note by its number, which it keeps for life. A tap can arrive long after the
// screen was drawn and must still find the right note.
static NSUInteger noteIndex(NSString *key) {
  NSScanner *scan = [NSScanner scannerWithString:key];
  scan.charactersToBeSkipped = nil;
  NSInteger number;
  if (![scan scanString:@"note-" intoString:nil] || ![scan scanInteger:&number] || !scan.atEnd || number<0) return NSNotFound;
  return [captures indexOfObjectPassingTest:^BOOL(NSDictionary *row, NSUInteger, BOOL *) {
    return [row[@"n"] isKindOfClass:NSNumber.class] && [row[@"n"] integerValue]==number;
  }];
}
// Notes saved before times were recorded are at least as old as the last save.
static bool stampInbox() {
  NSDate *saved = [NSFileManager.defaultManager attributesOfItemAtPath:inboxFile.path error:nil].fileModificationDate;
  NSMutableArray *rows = [NSMutableArray array];
  bool missing = false;
  for (NSDictionary *item in captures) {
    NSMutableDictionary *row = [item mutableCopy];
    if (![row[@"n"] isKindOfClass:NSNumber.class]) missing = true;
    if (![row[@"at"] isKindOfClass:NSNumber.class]) {
      row[@"at"] = @((long long)(saved ?: NSDate.date).timeIntervalSince1970);
      missing = true;
    }
    [rows addObject:row];
  }
  return !missing || saveInbox(numbered(rows));
}

static NSString *addCapture(NSString *input) {
  NSString *text = [input stringByTrimmingCharactersInSet:NSCharacterSet.whitespaceAndNewlineCharacterSet];
  if (!text.length) return @"Type a thought first.";
  if (text.length > 160) return @"Shorten this to 160 characters.";
  if ([text rangeOfCharacterFromSet:NSCharacterSet.controlCharacterSet].location != NSNotFound)
    return @"Keep this to one line.";
  NSMutableArray *rows = [captures mutableCopy];
  [rows insertObject:@{@"text":text,@"done":@NO,@"at":@((long long)NSDate.date.timeIntervalSince1970)} atIndex:0];
  if (!editNotes(rows,false)) return @"Couldn’t save locally. Your text is still here.";
  inboxOffset = 0;
  showingInbox = true;
  return nil;
}

static void inboxAction(NSString *action) {
  if ([action isEqual:@"inbox"]) showingInbox = true;
  else if ([action isEqual:@"priorities"]) showingInbox = false;
  else if ([action isEqual:@"older"] && inboxOffset+3<captures.count) inboxOffset+=3;
  else if ([action isEqual:@"newer"] && inboxOffset>=3) inboxOffset-=3;
  else if ([action hasPrefix:@"complete"]) {
    NSUInteger i=inboxOffset+[[action substringFromIndex:8] integerValue];
    if (i>=captures.count) return;
    if (!setDone(i,![captures[i][@"done"] boolValue])) NSBeep();
  }
}

static bool visibleItem(NSString *when) {
  if (!when.length) return true;
  bool negate = [when hasPrefix:@"!"];
  NSString *key = negate ? [when substringFromIndex:1] : when;
  bool value = [flags containsObject:key];
  if ([key isEqual:@"inbox"]) value = showingInbox;
  if ([key isEqual:@"emptyinbox"]) value = showingInbox && !captures.count;
  if ([key isEqual:@"older"]) value = showingInbox && inboxOffset+3<captures.count;
  if ([key isEqual:@"newer"]) value = showingInbox && inboxOffset>0;
  for (NSUInteger i=0; i<3; i++) {
    if ([key isEqual:[NSString stringWithFormat:@"row%lu",i]])
      value = showingInbox ? inboxOffset+i < captures.count : true;
    if ([key isEqual:[NSString stringWithFormat:@"done%lu",i]])
      value = showingInbox ? (inboxOffset+i<captures.count && [captures[inboxOffset+i][@"done"] boolValue])
                           : ([flags containsObject:[NSString stringWithFormat:@"task%lu",i]] != (i==0));
  }
  return value != negate;
}

static NSString *captureText(NSUInteger row) {
  if (inboxOffset+row>=captures.count) return @"";
  NSString *text = captures[inboxOffset+row][@"text"];
  // Preserve the original in storage. Normalise common Mac typography for Montserrat.
  for (NSString *quote in @[@"‘",@"’"]) text=[text stringByReplacingOccurrencesOfString:quote withString:@"'"];
  for (NSString *quote in @[@"“",@"”"]) text=[text stringByReplacingOccurrencesOfString:quote withString:@"\""];
  for (NSString *dash in @[@"—",@"–"]) text=[text stringByReplacingOccurrencesOfString:dash withString:@"-"];
  return text;
}
