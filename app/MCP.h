#pragma once
#include <iostream>
#include <string>

// `Touchstone --mcp` lets Claude Code and Codex talk to the running app over standard input
// and output. It opens no network port. Only the app itself changes notes or the display.
static NSDictionary *askApp(NSURL *folder, NSString *op, NSDictionary *fields) {
  NSURL *channel = [folder URLByAppendingPathComponent:@"agent" isDirectory:YES];
  NSArray *session = [[NSString stringWithContentsOfURL:[channel URLByAppendingPathComponent:@"session"] encoding:NSUTF8StringEncoding error:nil]
    componentsSeparatedByString:@" "];
  if (session.count!=2 || kill([session[0] intValue],0)) return agentError(@"Open the Touchstone app on this Mac first.");
  NSMutableDictionary *body = [fields mutableCopy];
  body[@"op"] = op;
  body[@"session"] = session[1];
  body[@"expires"] = @(NSDate.date.timeIntervalSince1970+4);
  NSURL *base = [channel URLByAppendingPathComponent:agentToken()];
  NSURL *reply = [base URLByAppendingPathExtension:@"reply"];
  if (![[NSJSONSerialization dataWithJSONObject:body options:0 error:nil] writeToURL:[base URLByAppendingPathExtension:@"ask"] atomically:YES])
    return agentError(@"Couldn’t reach the Touchstone app.");
  for (NSDate *limit=[NSDate dateWithTimeIntervalSinceNow:5];limit.timeIntervalSinceNow>0;usleep(50000)) {
    NSData *data = [NSData dataWithContentsOfURL:reply];
    if (!data) continue;
    [NSFileManager.defaultManager removeItemAtURL:reply error:nil];
    return [NSJSONSerialization JSONObjectWithData:data options:0 error:nil] ?: agentError(@"No answer from the Touchstone app.");
  }
  [NSFileManager.defaultManager removeItemAtURL:[base URLByAppendingPathExtension:@"ask"] error:nil];
  return agentError(@"No answer from the Touchstone app.");
}

static NSArray *agentTools() {
  auto tool = ^(NSString *name, NSString *about, NSDictionary *fields, NSArray *needed, BOOL readOnly) {
    return @{@"name":name,@"description":about,@"annotations":@{@"readOnlyHint":@(readOnly),@"destructiveHint":@NO,@"openWorldHint":@NO},
      @"inputSchema":@{@"type":@"object",@"properties":fields,@"required":needed,@"additionalProperties":@NO}};
  };
  auto text = ^(NSUInteger max) { return @{@"type":@"string",@"minLength":@1,@"maxLength":@(max)}; };
  NSDictionary *handle = @{@"type":@"string",@"pattern":@"^[a-f0-9]{32}$"}, *list = @{@"type":@"array",@"items":@{@"type":@"array"}};
  return @[
    tool(@"get_guide",@"Read how to design for this display and use these tools. Read it before designing a screen.",@{},@[],YES),
    tool(@"get_screen",@"See what the app is previewing and whether the device is connected. No note text is returned.",@{},@[],YES),
    tool(@"add_note",@"Save one note the user asked for. It appears on the device.",@{@"text":text(160)},@[@"text"],NO),
    tool(@"post_status",@"Post or replace this agent's single status line on the device. Use waiting or blocked when you need the user.",
      @{@"agent":@{@"type":@"string",@"pattern":@"^[A-Za-z0-9][A-Za-z0-9 _-]{0,23}$"},@"state":@{@"type":@"string",@"enum":@[@"working",@"waiting",@"blocked",@"done"]},@"detail":text(110)},
      @[@"agent",@"state",@"detail"],NO),
    tool(@"preview_screen",@"Preview a screen on the Mac. Nothing reaches the device. Give drawing commands for an 800x480 canvas, for example "
      "[[\"page\",\"home\",\"#112233\"],[\"text\",24,30,320,\"Hello\",24,\"#ffffff\"],[\"box\",24,80,200,60,\"#d0f678\",12],[\"hit\",24,80,200,60,\"timer\"]]. "
      "Also line(points,color,weight) and hit actions go:page, toggle:flag, set:flag, clear:flag, send:name (see get_taps), timer and reset. Text sizes are 14, 18, 20, 24, 32, 40 and 48.",
      @{@"landscape":list,@"portrait":list},@[@"landscape"],NO),
    tool(@"publish_screen",@"Ask the user on their Mac to put the current preview on the device.",@{@"preview_id":handle},@[@"preview_id"],NO),
    tool(@"get_taps",@"Read buttons the user pressed on the display: any hit area whose action is send:name. Call once to learn `latest`, "
      "then call again with after set to it and wait_seconds up to 50 to be told as soon as one is pressed.",
      @{@"after":@{@"type":@"integer",@"minimum":@0},@"wait_seconds":@{@"type":@"integer",@"minimum":@0,@"maximum":@50}},@[],YES),
    tool(@"ask_user",@"Ask the user one yes or no question on their Mac. The answer performs no action.",@{@"question":text(240)},@[@"question"],NO),
    tool(@"get_answer",@"Read the result of publish_screen or ask_user. Pending is not consent.",@{@"request_id":handle},@[@"request_id"],YES)];
}

static NSDictionary *callTool(NSURL *folder, NSString *name, NSDictionary *input) {
  if ([name isEqual:@"get_guide"]) {
    NSMutableString *guide = [NSMutableString string];
    for (NSString *file in @[@"AGENTS.md",@"README.md"])
      [guide appendFormat:@"%@\n\n",[NSString stringWithContentsOfURL:[NSBundle.mainBundle.resourceURL URLByAppendingPathComponent:[@"design/" stringByAppendingString:file]] encoding:NSUTF8StringEncoding error:nil] ?: @""];
    return @{@"guide":guide,@"folder":ownFolder().path};
  }
  if ([name isEqual:@"get_taps"]) {
    NSNumber *after = [input[@"after"] isKindOfClass:NSNumber.class] ? input[@"after"] : @0;
    NSDate *limit = [NSDate dateWithTimeIntervalSinceNow:[input[@"wait_seconds"] isKindOfClass:NSNumber.class] ? MIN(50,[input[@"wait_seconds"] doubleValue]) : 0];
    for (;;) {
      NSDictionary *reply = askApp(folder,@"taps",@{@"after":after});
      if (reply[@"error"] || [reply[@"taps"] count] || limit.timeIntervalSinceNow<=0) return reply;
      usleep(400000);
    }
  }
  if ([name isEqual:@"get_screen"]) return askApp(folder,@"screen",@{});
  if ([name isEqual:@"add_note"]) return askApp(folder,@"task",@{@"text":input[@"text"] ?: @""});
  if ([name isEqual:@"post_status"]) return askApp(folder,@"status",
    @{@"agent":input[@"agent"] ?: @"",@"state":input[@"state"] ?: @"",@"detail":input[@"detail"] ?: @""});
  if ([name isEqual:@"publish_screen"]) return askApp(folder,@"publish",@{@"preview":input[@"preview_id"] ?: @""});
  if ([name isEqual:@"ask_user"]) return askApp(folder,@"question",@{@"question":input[@"question"] ?: @""});
  if ([name isEqual:@"get_answer"]) return askApp(folder,@"answer",@{@"request":input[@"request_id"] ?: @""});
  if ([name isEqual:@"preview_screen"]) {
    NSString *problem = nil;
    NSData *json = compileDesign(nil,folder,(id)input,&problem);
    return json ? askApp(folder,@"preview",@{@"design":[NSJSONSerialization JSONObjectWithData:json options:0 error:nil]}) : agentError(problem);
  }
  return nil;
}

static int runMCP(NSURL *folder) {
  std::string line;
  while (std::getline(std::cin,line)) @autoreleasepool {
    NSDictionary *request = [NSJSONSerialization JSONObjectWithData:[NSData dataWithBytes:line.data() length:line.size()] options:0 error:nil];
    id number = [request isKindOfClass:NSDictionary.class] ? request[@"id"] : nil;
    if (!number) continue; // a notification
    NSString *method = request[@"method"];
    NSDictionary *input = [request[@"params"] isKindOfClass:NSDictionary.class] ? request[@"params"] : @{}, *result = nil, *error = nil;
    if ([method isEqual:@"initialize"]) result = @{@"protocolVersion":input[@"protocolVersion"] ?: @"2025-06-18",@"capabilities":@{@"tools":@{}},
      @"serverInfo":@{@"name":@"touchstone",@"version":[NSBundle.mainBundle objectForInfoDictionaryKey:@"CFBundleShortVersionString"] ?: @"0"},
      @"instructions":@"Touchstone is a small display on the user's desk. Call get_guide before designing for it. Post a status only when asked. Preview before publishing. An answer never authorises unrelated actions."};
    else if ([method isEqual:@"ping"]) result = @{};
    else if ([method isEqual:@"tools/list"]) result = @{@"tools":agentTools()};
    else if ([method isEqual:@"tools/call"]) {
      NSDictionary *reply = callTool(folder,input[@"name"],[input[@"arguments"] isKindOfClass:NSDictionary.class] ? input[@"arguments"] : @{});
      if (!reply) error = @{@"code":@-32602,@"message":@"Unknown tool"};
      else {
        NSString *text = reply[@"error"] ?: [[NSString alloc] initWithData:[NSJSONSerialization dataWithJSONObject:reply options:0 error:nil] encoding:NSUTF8StringEncoding];
        result = @{@"content":@[@{@"type":@"text",@"text":text}],@"isError":@(reply[@"error"]!=nil)};
      }
    } else error = @{@"code":@-32601,@"message":@"Method not found"};
    NSMutableDictionary *answer = [@{@"jsonrpc":@"2.0",@"id":number} mutableCopy];
    answer[error ? @"error" : @"result"] = error ?: result;
    NSData *json = [NSJSONSerialization dataWithJSONObject:answer options:NSJSONWritingWithoutEscapingSlashes error:nil];
    fwrite(json.bytes,1,json.length,stdout);
    fputc('\n',stdout);
    fflush(stdout);
  }
  return 0;
}
