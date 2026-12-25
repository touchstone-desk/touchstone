#pragma once
#include <unistd.h>

// MCP processes submit bounded requests here. Only the app's main thread edits
// captures or LVGL. Answers live in memory and are addressed by random handles.
static NSString *agentToken() {
  return [[NSUUID.UUID.UUIDString lowercaseString] stringByReplacingOccurrencesOfString:@"-" withString:@""];
}
static NSDictionary *agentError(NSString *message) { return @{@"error":message}; }
static BOOL agentLine(id text, NSUInteger max) {
  return [text isKindOfClass:NSString.class] && [text length]<=max &&
    [text stringByTrimmingCharactersInSet:NSCharacterSet.whitespaceAndNewlineCharacterSet].length &&
    [text rangeOfCharacterFromSet:NSCharacterSet.controlCharacterSet].location==NSNotFound;
}

static NSDictionary *agentStatus(NSDictionary *request) {
  NSString *agent=request[@"agent"], *state=request[@"state"], *detail=request[@"detail"];
  if (!agentLine(agent,24) || !agentLine(detail,110) ||
      ![@[@"working",@"waiting",@"done",@"blocked"] containsObject:state])
    return agentError(@"Invalid status.");
  NSString *text=[NSString stringWithFormat:@"%@ · %@ · %@",agent,state,detail];
  NSMutableArray *rows=[captures mutableCopy];
  NSUInteger index=[rows indexOfObjectPassingTest:^BOOL(NSDictionary *row, NSUInteger i, BOOL *stop) {
    return [row[@"slateAgent"] isEqual:agent];
  }];
  if (index!=NSNotFound) {
    if ([rows[index][@"text"] isEqual:text]) return @{@"status":@"unchanged"};
    [rows removeObjectAtIndex:index];
  }
  [rows insertObject:@{@"text":text,@"done":@NO,@"slateAgent":agent,
                       @"at":@((long long)NSDate.date.timeIntervalSince1970)} atIndex:0];
  if (!editNotes(rows,false)) return agentError(@"Could not save status.");
  return @{@"status":@"saved_on_mac"};
}

@interface SlateAgent : NSObject
@property DeskController *desk;
@property NSURL *folder;
@property NSString *session;
@property NSMutableDictionary *answers;
@property NSMutableArray<NSDictionary *> *taps;
@property long long lastTap;
@property NSString *previewID;
@property NSData *previewData;
@property NSString *previewName;
@property BOOL previewPortrait;
@end

@implementation SlateAgent
- (NSString *)currentID {
  if (self.previewData!=self.desk.lastValid || self.previewPortrait!=self.desk.portrait ||
      ![self.previewName isEqual:self.desk.selected]) {
    self.previewData=self.desk.lastValid;
    self.previewName=self.desk.selected;
    self.previewPortrait=self.desk.portrait;
    self.previewID=agentToken();
  }
  return self.previewID;
}
- (NSDictionary *)screen {
  NSURL *dir=self.folder.URLByDeletingLastPathComponent;
  NSURL *link=[dir URLByAppendingPathComponent:@"link-status.json"];
  NSDate *modified=[NSFileManager.defaultManager attributesOfItemAtPath:link.path error:nil].fileModificationDate;
  NSData *data=[NSData dataWithContentsOfURL:link];
  NSDictionary *event=data ? [NSJSONSerialization JSONObjectWithData:data options:0 error:nil] : nil;
  BOOL online=modified && modified.timeIntervalSinceNow > -25 &&
    [@[@"delivered",@"layout_applied",@"layout_rejected"] containsObject:event[@"event"]];
  NSFileHandle *file=[NSFileHandle fileHandleForReadingFromURL:[dir URLByAppendingPathComponent:@"layout.applied"] error:nil];
  NSData *header=[file readDataOfLength:17];
  [file closeFile];
  int count=header.length==17 ? ((const uint8_t *)header.bytes)[16] : -1;
  return @{@"preview_id":self.currentID,@"mac_design":self.desk.selected,
           @"mac_page":activePage,@"mac_pages":[pages.allKeys sortedArrayUsingSelector:@selector(compare:)],
           @"portrait":@(self.desk.portrait),@"device_connected":@(online),
           @"last_acknowledged":count<0 ? @"unknown" : count==0 ? @"the example dashboard" :
             [NSString stringWithFormat:@"%d custom pages",count],
           @"device_page":@"unreported"};
}
- (NSDictionary *)review:(NSDictionary *)req publish:(BOOL)publish {
  DeskController *desk=self.desk;
  if (desk.window.attachedSheet || !desk.publishButton.enabled) return agentError(@"The Touchstone app is busy.");
  NSString *preview=self.currentID;
  if (publish && (![preview isEqual:req[@"preview"]] || desk.portrait))
    return agentError(@"Request the current landscape preview first.");
  if (publish && ![[self screen][@"device_connected"] boolValue])
    return agentError(@"Device offline. No publication queued.");
  if (!publish && !agentLine(req[@"question"],240)) return agentError(@"Invalid question.");
  NSString *key=agentToken();
  if (self.answers.count>=64) [self.answers removeObjectForKey:self.answers.allKeys.firstObject];
  self.answers[key]=@"pending";
  NSAlert *alert=[NSAlert new];
  alert.messageText=publish ? @"Send this preview to your Touchstone?" : @"An agent asks for your input";
  alert.informativeText=publish ?
    [NSString stringWithFormat:@"It replaces what is on the device now, %lu pages in all.",(unsigned long)pages.count] :
    [NSString stringWithFormat:@"%@\n\nYour answer goes to the requesting agent. Nothing else happens.",req[@"question"]];
  [alert addButtonWithTitle:@"Cancel"].keyEquivalent=@"\e";
  [alert addButtonWithTitle:publish ? @"Publish" : @"Yes"];
  if (!publish) [alert addButtonWithTitle:@"No"];
  [alert.window setDefaultButtonCell:nil];
  [desk.window makeKeyAndOrderFront:nil];
  [alert beginSheetModalForWindow:desk.window completionHandler:^(NSModalResponse result) {
    if (result!=NSAlertSecondButtonReturn) {
      self.answers[key]=result==NSAlertThirdButtonReturn ? @"no" : @"cancelled";
    } else if (!publish) self.answers[key]=@"yes";
    else if (![preview isEqual:self.currentID] || !desk.publishButton.enabled ||
             ![[self screen][@"device_connected"] boolValue]) self.answers[key]=@"expired";
    else {
      self.answers[key]=@"publishing";
      desk.publishResult=^(NSString *status) { self.answers[key]=status; };
      [desk publish:nil];
    }
  }];
  return @{@"request_id":key,@"status":@"pending",@"answer_on":@"Mac"};
}
// Buttons the owner pressed, for any agent waiting on them. The last hundred are remembered.
- (void)press:(NSString *)name {
  NSDateFormatter *format=[NSDateFormatter new];
  format.dateFormat=@"HH:mm:ss";
  [self.taps addObject:@{@"id":@(++self.lastTap),@"button":name,@"at":[format stringFromDate:NSDate.date]}];
  if (self.taps.count>100) [self.taps removeObjectAtIndex:0];
}
- (NSDictionary *)handle:(NSDictionary *)req {
  NSString *op=req[@"op"];
  DeskController *desk=self.desk;
  if ([op isEqual:@"screen"]) return self.screen;
  if ([op isEqual:@"taps"]) {
    long long after=[req[@"after"] isKindOfClass:NSNumber.class] ? [req[@"after"] longLongValue] : 0;
    return @{@"latest":@(self.lastTap),@"taps":[self.taps filteredArrayUsingPredicate:
      [NSPredicate predicateWithBlock:^BOOL(NSDictionary *tap, NSDictionary *) { return [tap[@"id"] longLongValue]>after; }]]};
  }
  if ([op isEqual:@"answer"]) {
    NSString *key=req[@"request"];
    if (!agentLine(key,32) || !self.answers[key]) return agentError(@"Unknown or expired request.");
    return @{@"status":self.answers[key]};
  }
  if ([op isEqual:@"question"] || [op isEqual:@"publish"])
    return [self review:req publish:[op isEqual:@"publish"]];
  if (desk.window.attachedSheet) return agentError(@"Answer the open question on the Mac first.");
  if ([op isEqual:@"preview"]) {
    NSDictionary *design=req[@"design"];
    if (![design isKindOfClass:NSDictionary.class] || !design[@"landscape"] || !design[@"portrait"])
      return agentError(@"Expected a complete preview.");
    NSData *json=[NSJSONSerialization dataWithJSONObject:design options:0 error:nil];
    if (desk.portrait) [desk rotate:nil];
    if (![desk applyData:json name:@"agent"]) return agentError(@"Invalid preview.");
    desk.status.stringValue=@"An agent’s preview. Your own screen is unchanged.";
    return self.screen;
  }
  NSDictionary *reply;
  if ([op isEqual:@"task"] && agentLine(req[@"text"],160)) {
    NSString *error=addCapture(req[@"text"]);
    reply=error ? agentError(error) : @{@"status":@"saved_on_mac"};
  } else if ([op isEqual:@"status"]) reply=agentStatus(req);
  else return agentError(@"Invalid request.");
  if (!reply[@"error"] && [desk.selected isEqual:@"founder"]) {
    [desk showLayout:@"founder"];
    desk.status.stringValue=@"An agent posted an update.";
  }
  return reply;
}
- (void)poll {
  NSFileManager *fm=NSFileManager.defaultManager;
  for (NSString *file in [fm contentsOfDirectoryAtPath:self.folder.path error:nil]) {
    if (![file hasSuffix:@".ask"] || file.length!=36) continue;
    NSURL *url=[self.folder URLByAppendingPathComponent:file];
    NSDictionary *attrs=[fm attributesOfItemAtPath:url.path error:nil];
    NSData *bytes=attrs.fileSize<=600*1024 && [attrs.fileType isEqual:NSFileTypeRegular] ?
      [NSData dataWithContentsOfURL:url] : nil;
    if (![fm removeItemAtURL:url error:nil] || !bytes) continue;
    NSDictionary *req=[NSJSONSerialization JSONObjectWithData:bytes options:0 error:nil];
    if (![req isKindOfClass:NSDictionary.class] || ![self.session isEqual:req[@"session"]] ||
        ![req[@"expires"] isKindOfClass:NSNumber.class] || [req[@"expires"] doubleValue]<NSDate.date.timeIntervalSince1970) continue;
    NSDictionary *result=[self handle:req];
    NSURL *reply=[url.URLByDeletingPathExtension URLByAppendingPathExtension:@"reply"];
    [[NSJSONSerialization dataWithJSONObject:result options:0 error:nil] writeToURL:reply atomically:YES];
  }
}
- (BOOL)start:(NSURL *)dir controller:(DeskController *)controller {
  self.desk=controller;
  self.answers=[NSMutableDictionary dictionary];
  self.taps=[NSMutableArray array];
  self.session=agentToken();
  self.folder=[dir URLByAppendingPathComponent:@"agent" isDirectory:YES];
  NSFileManager *fm=NSFileManager.defaultManager;
  if (![fm createDirectoryAtURL:self.folder withIntermediateDirectories:NO attributes:@{NSFilePosixPermissions:@0700} error:nil]) {
    NSDictionary *a=[fm attributesOfItemAtPath:self.folder.path error:nil];
    if (![a.fileType isEqual:NSFileTypeDirectory] || a.fileOwnerAccountID.unsignedIntValue!=getuid() ||
        (a.filePosixPermissions & 077)) return NO;
  }
  NSString *session=[NSString stringWithFormat:@"%d %@",getpid(),self.session];
  if (![session writeToURL:[self.folder URLByAppendingPathComponent:@"session"] atomically:YES encoding:NSUTF8StringEncoding error:nil]) return NO;
  [NSTimer scheduledTimerWithTimeInterval:.2 repeats:YES block:^(NSTimer *timer){ [self poll]; }];
  return YES;
}
@end
