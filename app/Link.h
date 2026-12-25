#pragma once
#import <Network/Network.h>
#import <Security/Security.h>
#import <CommonCrypto/CommonDigest.h>

// The device calls this Mac over the home network. TLS 1.2 with a private key shared once
// over USB, so nothing else on the network can read notes or pretend to be either side.
static int linkPort() { const char *chosen = getenv("TOUCHSTONE_PORT"); return chosen ? atoi(chosen) : 48652; }

static NSString *sha256(NSString *text) {
  NSData *data = [text dataUsingEncoding:NSUTF8StringEncoding];
  unsigned char digest[CC_SHA256_DIGEST_LENGTH];
  CC_SHA256(data.bytes,(CC_LONG)data.length,digest);
  NSMutableString *hex = [NSMutableString string];
  for (unsigned char byte : digest) [hex appendFormat:@"%02x",byte];
  return hex;
}

// The display font holds printable ASCII. Keep the full text on the Mac.
static NSString *plainText(NSString *text) {
  NSDictionary *swaps = @{@"‘":@"'",@"’":@"'",@"“":@"\"",@"”":@"\"",@"—":@"-",@"–":@"-",@"…":@"...",@"·":@"-"};
  for (NSString *mark in swaps) text = [text stringByReplacingOccurrencesOfString:mark withString:swaps[mark]];
  text = text.decomposedStringWithCompatibilityMapping;
  NSMutableString *out = [NSMutableString string];
  [text enumerateSubstringsInRange:NSMakeRange(0,text.length) options:NSStringEnumerationByComposedCharacterSequences
    usingBlock:^(NSString *part, NSRange, NSRange, BOOL *) {
      unichar c = [part characterAtIndex:0]; // the base letter, without its accents
      [out appendString:c>=32 && c<=126 ? [part substringToIndex:1] : @"?"];
    }];
  return out.length>160 ? [out substringToIndex:160] : out.length ? out : @"?";
}

static NSString *pairKey(NSURL *folder, bool create) {
  NSURL *file = [folder URLByAppendingPathComponent:@"pair.key"];
  NSString *key = [NSString stringWithContentsOfURL:file encoding:NSUTF8StringEncoding error:nil];
  if (key.length==64) return key;
  if (!create) return nil;
  unsigned char bytes[32];
  if (SecRandomCopyBytes(kSecRandomDefault,sizeof bytes,bytes)!=errSecSuccess) return nil;
  NSMutableString *hex = [NSMutableString string];
  for (unsigned char byte : bytes) [hex appendFormat:@"%02x",byte];
  return [NSFileManager.defaultManager createFileAtPath:file.path contents:[hex dataUsingEncoding:NSASCIIStringEncoding]
    attributes:@{NSFilePosixPermissions:@0600}] ? hex : nil;
}

static dispatch_data_t linkBytes(NSData *data) {
  return dispatch_data_create(data.bytes,data.length,nil,DISPATCH_DATA_DESTRUCTOR_DEFAULT);
}

@interface DeviceLink : NSObject
@property NSURL *folder;
@property(copy) void (^changed)(NSString *event);
@property(copy) void (^tapped)(NSString *what);
@property(readonly) BOOL listening;
- (BOOL)start;
- (void)stop;
@end

@implementation DeviceLink {
  dispatch_queue_t queue;
  dispatch_source_t timer;
  nw_listener_t listener;
  nw_connection_t device;
  NSMutableData *received;
  NSArray *rows;
  NSDate *inboxDate, *requestDate;
  NSData *pendingLayout;
  long long seq, pendingSeq, revision, sentRevision, ackedRevision;
  NSTimeInterval sentAt;
  bool looked;
  NSMutableArray<NSString *> *seenTaps;
}
- (BOOL)listening { return listener!=nil; }
- (NSURL *)file:(NSString *)name { return [self.folder URLByAppendingPathComponent:name]; }
- (void)tell:(NSString *)event {
  NSData *json = [NSJSONSerialization dataWithJSONObject:@{@"event":event} options:0 error:nil];
  [json writeToURL:[self file:@"link-status.json"] atomically:YES];
  dispatch_async(dispatch_get_main_queue(),^{ if (self.changed) self.changed(event); });
}

- (BOOL)start {
  NSString *key = pairKey(self.folder,false);
  if (!key || listener) return listener!=nil;
  NSMutableData *secret = [NSMutableData data];
  for (NSUInteger i=0;i<64;i+=2) {
    unsigned byte = 0;
    [[NSScanner scannerWithString:[key substringWithRange:NSMakeRange(i,2)]] scanHexInt:&byte];
    uint8_t value = byte;
    [secret appendBytes:&value length:1];
  }
  queue = dispatch_queue_create("touchstone.link",DISPATCH_QUEUE_SERIAL);
  nw_parameters_t parameters = nw_parameters_create_secure_tcp(^(nw_protocol_options_t tls) {
    sec_protocol_options_t options = nw_tls_copy_sec_protocol_options(tls);
    sec_protocol_options_set_min_tls_protocol_version(options,tls_protocol_version_TLSv12);
    sec_protocol_options_set_max_tls_protocol_version(options,tls_protocol_version_TLSv12);
    sec_protocol_options_append_tls_ciphersuite(options,(tls_ciphersuite_t)TLS_PSK_WITH_AES_128_GCM_SHA256);
    sec_protocol_options_add_pre_shared_key(options,linkBytes(secret),
      linkBytes([@"slate" dataUsingEncoding:NSASCIIStringEncoding]));
  },^(nw_protocol_options_t tcp) {
    nw_tcp_options_set_no_delay(tcp,true);
    nw_tcp_options_set_enable_keepalive(tcp,true);
  });
  nw_parameters_set_reuse_local_address(parameters,true);
  listener = nw_listener_create_with_port([NSString stringWithFormat:@"%d",linkPort()].UTF8String,parameters);
  if (!listener) return NO;
  // Lets the device find this Mac again when the router gives it a new address.
  nw_listener_set_advertise_descriptor(listener,nw_advertise_descriptor_create_bonjour_service(nil,"_touchstone._tcp",nil));
  nw_listener_set_queue(listener,queue);
  __weak DeviceLink *weakSelf = self;
  nw_listener_set_new_connection_handler(listener,^(nw_connection_t connection) { [weakSelf greet:connection]; });
  nw_listener_set_state_changed_handler(listener,^(nw_listener_state_t state, nw_error_t) {
    if (state==nw_listener_state_ready) [weakSelf tell:@"listening"];
    if (state==nw_listener_state_failed) { [weakSelf tell:@"unavailable"]; [weakSelf retry]; }
  });
  nw_listener_start(listener);
  timer = dispatch_source_create(DISPATCH_SOURCE_TYPE_TIMER,0,0,queue);
  dispatch_source_set_timer(timer,DISPATCH_TIME_NOW,50*NSEC_PER_MSEC,10*NSEC_PER_MSEC);
  dispatch_source_set_event_handler(timer,^{ [weakSelf step]; });
  dispatch_resume(timer);
  return YES;
}
- (void)retry { // on queue
  if (listener) nw_listener_cancel(listener);
  listener = nil;
  if (timer) dispatch_source_cancel(timer);
  timer = nil;
  dispatch_after(dispatch_time(DISPATCH_TIME_NOW,3*NSEC_PER_SEC),dispatch_get_main_queue(),^{ [self start]; });
}
- (void)stop {
  if (!queue) return;
  dispatch_sync(queue,^{
    if (listener) nw_listener_cancel(listener);
    if (device) nw_connection_cancel(device);
    if (timer) dispatch_source_cancel(timer);
    listener = nil; device = nil; timer = nil;
  });
}

- (void)greet:(nw_connection_t)connection {
  __weak DeviceLink *weakSelf = self;
  nw_connection_set_queue(connection,queue);
  nw_connection_set_state_changed_handler(connection,^(nw_connection_state_t state, nw_error_t) {
    DeviceLink *me = weakSelf;
    if (!me) return;
    if (state==nw_connection_state_ready) [me begin:connection];
    if (state==nw_connection_state_failed || state==nw_connection_state_cancelled || state==nw_connection_state_waiting) {
      nw_connection_cancel(connection);
      if (me->device==connection) { me->device = nil; [me tell:@"disconnected"]; }
    }
  });
  nw_connection_start(connection);
  // An unproven caller may not hold a place for long.
  dispatch_after(dispatch_time(DISPATCH_TIME_NOW,6*NSEC_PER_SEC),queue,^{
    DeviceLink *me = weakSelf;
    if (me && me->device!=connection) nw_connection_cancel(connection);
  });
}
- (void)begin:(nw_connection_t)connection { // the handshake proved it holds the key
  if (device) nw_connection_cancel(device);  // the same device, back after losing power
  device = connection;
  received = [NSMutableData data];
  seq = pendingSeq = 0;
  ackedRevision = -1;
  pendingLayout = nil;
  requestDate = nil;
  looked = false;
  sentAt = 0;
  [self tell:@"connected"];
  [self listen:connection];
}
- (void)listen:(nw_connection_t)connection {
  __weak DeviceLink *weakSelf = self;
  nw_connection_receive(connection,1,256,^(dispatch_data_t content, nw_content_context_t, bool complete, nw_error_t error) {
    DeviceLink *me = weakSelf;
    if (!me || me->device!=connection) return;
    if (content) {
      dispatch_data_apply(content,^bool(dispatch_data_t, size_t, const void *bytes, size_t size) {
        [me->received appendBytes:bytes length:size];
        return true;
      });
      if (![me readReplies]) { nw_connection_cancel(connection); return; }
    }
    if (complete || error) nw_connection_cancel(connection);
    else [me listen:connection];
  });
}
- (void)send:(NSData *)packet {
  nw_connection_t to = device;
  sentAt = NSProcessInfo.processInfo.systemUptime;
  nw_connection_send(to,linkBytes(packet),NW_CONNECTION_DEFAULT_MESSAGE_CONTEXT,true,^(nw_error_t error) {
    if (error) nw_connection_cancel(to);
  });
}

// "TAP 41 set:note-3". Confirm every copy, but act on each only once.
- (bool)takeTap:(NSString *)line {
  NSArray *parts = [line componentsSeparatedByString:@" "];
  if (parts.count!=3 || [line rangeOfString:@"^TAP [0-9]{1,10} (send|set|clear|go):[a-z][a-z0-9_-]{0,31}$" options:NSRegularExpressionSearch].location==NSNotFound) return false;
  nw_connection_send(device,linkBytes([[NSString stringWithFormat:@"GOT %@\n",parts[1]] dataUsingEncoding:NSASCIIStringEncoding]),
    NW_CONNECTION_DEFAULT_MESSAGE_CONTEXT,true,^(nw_error_t) {});
  if (!seenTaps) seenTaps = [NSMutableArray array];
  if ([seenTaps containsObject:parts[1]]) return true;
  [seenTaps addObject:parts[1]];
  if (seenTaps.count>64) [seenTaps removeObjectAtIndex:0];
  NSString *what = parts[2];
  dispatch_async(dispatch_get_main_queue(),^{ if (self.tapped) self.tapped(what); });
  return true;
}
- (bool)readReplies {
  if (received.length>2048) return false;
  for (;;) {
    NSRange end = [received rangeOfData:[NSData dataWithBytes:"\n" length:1] options:0 range:NSMakeRange(0,received.length)];
    if (end.location==NSNotFound) return true;
    NSString *line = [[NSString alloc] initWithData:[received subdataWithRange:NSMakeRange(0,end.location)] encoding:NSASCIIStringEncoding];
    [received replaceBytesInRange:NSMakeRange(0,NSMaxRange(end)) withBytes:nullptr length:0];
    if ([line hasPrefix:@"TAP "]) {
      if (![self takeTap:line]) return false;
      continue;
    }
    bool yes = [line isEqual:[NSString stringWithFormat:@"ACK %lld",pendingSeq]];
    bool no = [line isEqual:[NSString stringWithFormat:@"NACK %lld",pendingSeq]];
    if (!pendingSeq || (!yes && !(no && pendingLayout))) return false;
    if (pendingLayout) {
      if (yes) [pendingLayout writeToURL:[self file:@"layout.applied"] atomically:YES];
      else {
        [[pendingLayout subdataWithRange:NSMakeRange(0,16)] writeToURL:[self file:@"layout.rejected"] atomically:YES];
        NSData *applied = [NSData dataWithContentsOfURL:[self file:@"layout.applied"]];
        if (applied && ![applied isEqual:pendingLayout]) looked = false; // send the last good one instead
      }
      pendingLayout = nil;
      [self tell:yes ? @"layout_applied" : @"layout_rejected"];
    } else {
      ackedRevision = sentRevision;
      [self tell:@"delivered"];
    }
    pendingSeq = 0;
  }
}

- (void)readInbox {
  NSURL *file = [self file:@"inbox.json"];
  NSDate *date = [NSFileManager.defaultManager attributesOfItemAtPath:file.path error:nil].fileModificationDate;
  if (!date || [date isEqual:inboxDate]) return;
  inboxDate = date;
  id list = [NSJSONSerialization JSONObjectWithData:[NSData dataWithContentsOfURL:file] ?: NSData.data options:0 error:nil];
  if (![list isKindOfClass:NSArray.class]) return; // keep the last good notes
  NSMutableArray *next = [NSMutableArray array];
  NSUInteger count = [list count];
  for (NSUInteger i=0;i<MIN(count,12);i++) {
    NSDictionary *row = list[i];
    if (![row isKindOfClass:NSDictionary.class] || ![row[@"text"] isKindOfClass:NSString.class] ||
        ![row[@"done"] isKindOfClass:NSNumber.class]) return;
    NSString *name = [NSString stringWithFormat:@"%lu|%@",(unsigned long)(count-1-i),row[@"text"]];
    [next addObject:@{@"id":[sha256(name) substringToIndex:16],@"text":plainText(row[@"text"]),
                      @"done":[row[@"done"] boolValue] ? @YES : @NO}];
  }
  if ([next isEqual:rows]) return;
  rows = next;
  revision++;
}

- (void)step {
  if (!device) return;
  [self readInbox];
  NSTimeInterval now = NSProcessInfo.processInfo.systemUptime;
  if (pendingSeq) {
    if (now-sentAt>(pendingLayout ? 15 : 5)) nw_connection_cancel(device);
    return;
  }
  // The device first proves it is reading with one ordinary update.
  if (ackedRevision>=0) {
    NSURL *request = [self file:@"layout.request"];
    NSDate *date = [NSFileManager.defaultManager attributesOfItemAtPath:request.path error:nil].fileModificationDate;
    if (!looked || !(date==requestDate || [date isEqual:requestDate])) {
      bool first = !looked;
      looked = true;
      requestDate = date;
      NSData *data = date ? [NSData dataWithContentsOfURL:request] : nil;
      NSData *rejected = [NSData dataWithContentsOfURL:[self file:@"layout.rejected"]];
      if (data.length>=16 && [rejected isEqual:[data subdataWithRange:NSMakeRange(0,16)]]) data = nil;
      if (first && !data) data = [NSData dataWithContentsOfURL:[self file:@"layout.applied"]];
      if (data.length>=17 && data.length<=256*1024) {
        pendingSeq = ++seq;
        pendingLayout = data;
        NSMutableData *packet = [[[NSString stringWithFormat:@"UI1 %lld %lu\n",seq,(unsigned long)data.length]
          dataUsingEncoding:NSASCIIStringEncoding] mutableCopy];
        [packet appendData:data];
        [self send:packet];
        return;
      }
    }
  }
  if (ackedRevision==revision && now-sentAt<10) return;
  NSDateFormatter *format = [NSDateFormatter new];
  format.locale = [NSLocale localeWithLocaleIdentifier:@"en_US_POSIX"];
  format.dateFormat = @"HH:mm";
  NSString *clock = [format stringFromDate:NSDate.date];
  format.dateFormat = @"EEE, MMM d";
  pendingSeq = ++seq;
  sentRevision = revision;
  NSDictionary *update = @{@"v":@1,@"seq":@(seq),@"time":clock,@"date":[format stringFromDate:NSDate.date],@"rows":rows ?: @[],@"taps":@YES};
  NSMutableData *packet = [[NSJSONSerialization dataWithJSONObject:update options:NSJSONWritingWithoutEscapingSlashes error:nil] mutableCopy];
  [packet appendBytes:"\n" length:1];
  [self send:packet];
}
@end
