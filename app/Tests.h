#pragma once
// Run with: Touchstone --test
static void runTests() {
  NSData *founder = layoutData(@"founder");
  assert(renderLayout(founder,false));
  clickLayout(185,365);
  assert([flags containsObject:@"task1"]);
  clickLayout(84,191);
  assert(deadline > nowSeconds());
  deadline -= 20;
  tickLayout();
  assert(remaining <= 1480);
  setOrientation(true);
  assert(renderLayout(founder,true));
  assert([flags containsObject:@"task1"]);
  clickLayout(216,350);
  assert(![flags containsObject:@"task1"]);
  clickLayout(88,180);
  assert(!deadline && remaining < 1500);
  clickLayout(180,180);
  assert(!deadline && remaining==1500);
  for (bool p : {true,false}) {
    setOrientation(p);
    assert(renderLayout(founder,p));
    int x=p?130:560;
    clickLayout(x,p?640:290);
    assert([activePage isEqual:@"claude"]);
    clickLayout(32,30);
    assert([activePage isEqual:@"home"]);
    clickLayout(x,p?480:128);
    assert([activePage isEqual:@"meeting"]);
    clickLayout(220,p?450:400);
    assert([activePage isEqual:@"research"]);
    clickLayout(220,p?450:400);
    assert([activePage isEqual:@"decision"]);
    clickLayout(220,p?450:400);
    assert([flags containsObject:@"review"]);
    clickLayout(30,30);
    clickLayout(x,p?744:414);
    assert([activePage isEqual:@"decision"]);
    clickLayout(220,p?450:400);
    assert(![flags containsObject:@"review"]);
    clickLayout(30,30);
    assert(renderLayout(layoutData(@"minimal"),p));
    clickLayout(p?240:590,p?500:240);
    assert(deadline>0);
    clickLayout(p?240:590,p?500:240);
    assert(!deadline);
    assert(renderLayout(layoutData(@"custom"),p));
    assert(!renderLayout([@"{}" dataUsingEncoding:NSUTF8StringEncoding],p));
    assert(currentLayout);
    lv_refr_now(display);
  }

  NSURL *file = [NSURL fileURLWithPath:[NSTemporaryDirectory() stringByAppendingPathComponent:NSUUID.UUID.UUIDString]];
  assert(loadInbox(file));
  assert(addCapture(@"   ") && addCapture(@"a\nb") && captures.count==0);
  assert(addCapture([@"x" stringByPaddingToLength:161 withString:@"x" startingAtIndex:0]));
  assert(!addCapture(@"  First  "));
  assert(!addCapture(@"Second") && !addCapture(@"Third") && !addCapture(@"{clock}"));
  assert([captureText(0) isEqual:@"{clock}"]);
  for (bool p : {false,true}) {
    setOrientation(p);
    assert(renderLayout(founder,p));
    int y=p?230:244;
    assert(showingInbox && visibleItem(@"older"));
    clickLayout(180,y+74);
    assert(visibleItem(@"done0")==!p);
    clickLayout(416,y+24);
    assert(inboxOffset==3 && [captureText(0) isEqual:@"First"]);
    clickLayout(366,y+24);
    assert(inboxOffset==0);
    clickLayout(74,y+25);
    assert(!showingInbox);
    clickLayout(180,y+25);
    assert(showingInbox);
    lv_refr_now(display);
  }
  captures = @[];
  assert(loadInbox(file) && captures.count==4 && ![captures[0][@"done"] boolValue]);

  // Ticks and picks from a layout change the right saved note and keep its time.
  assert([captures[0][@"at"] isKindOfClass:NSNumber.class]);
  NSData *notes = [@"{\"version\":1,\"landscape\":{\"home\":{\"bg\":\"#000000\",\"items\":["
    "{\"type\":\"hit\",\"x\":0,\"y\":0,\"w\":100,\"h\":100,\"action\":\"toggle:note-0\"},"
    "{\"type\":\"hit\",\"x\":100,\"y\":0,\"w\":100,\"h\":100,\"action\":\"go:note-1\"},"
    "{\"type\":\"hit\",\"x\":200,\"y\":0,\"w\":100,\"h\":100,\"action\":\"toggle:note-99\"}]},"
    "\"note-1\":{\"bg\":\"#000000\",\"items\":[]}}}" dataUsingEncoding:NSUTF8StringEncoding];
  __block int closings = 0, edits = 0;
  inboxChanged = ^(bool closing) { closing ? ++closings : ++edits; };
  setOrientation(false);
  assert(renderLayout(notes,false));
  id time = captures[3][@"at"];
  clickLayout(50,50);
  assert(closings==1 && [flags containsObject:@"note-0"] && [captures[3][@"text"] isEqual:@"First"]);
  assert(!addCapture(@"Arrived later") && captures.count==5 && edits==1);
  captures = @[];
  assert(loadInbox(file) && [captures[4][@"done"] boolValue] && [captures[4][@"at"] isEqual:time]);
  assert(![captures[3][@"done"] boolValue]);
  clickLayout(50,50);
  assert(![captures[4][@"done"] boolValue] && ![flags containsObject:@"note-0"]);
  assert(setNow(0));
  clickLayout(150,50);
  assert([activePage isEqual:@"note-1"] && [captures[3][@"now"] boolValue] && !captures[0][@"now"]);
  NSArray *before = captures;
  activePage = @"home";
  clickLayout(250,50);
  assert([captures isEqual:before]);
  for (NSString *key in @[@"note-",@"note--1",@"note-5",@"note-1x",@"note- 1",@"task1"]) assert(noteIndex(key)==NSNotFound);
  // Older notes gain a time once. Existing times stay.
  assert([[@"[{\"text\":\"Old\",\"done\":false},{\"text\":\"Timed\",\"done\":false,\"at\":5}]"
    dataUsingEncoding:NSUTF8StringEncoding] writeToURL:file atomically:YES]);
  assert([NSFileManager.defaultManager setAttributes:@{NSFileModificationDate:[NSDate dateWithTimeIntervalSince1970:1000]}
    ofItemAtPath:file.path error:nil]);
  assert(loadInbox(file) && stampInbox() && loadInbox(file));
  assert([captures[0][@"at"] isEqual:@1000] && [captures[1][@"at"] isEqual:@5]);
  // A note keeps its number when others come and go, so a late tap cannot hit its neighbour.
  assert([[@"[{\"text\":\"C\",\"done\":false},{\"text\":\"B\",\"done\":false},{\"text\":\"A\",\"done\":false}]"
    dataUsingEncoding:NSUTF8StringEncoding] writeToURL:file atomically:YES] && loadInbox(file) && stampInbox());
  NSMutableArray *without = [captures mutableCopy];
  [without removeObjectAtIndex:1];
  assert(noteIndex(@"note-2")==0 && noteIndex(@"note-0")==2 && editNotes(without,false) && !addCapture(@"D"));
  assert(noteIndex(@"note-1")==NSNotFound && noteIndex(@"note-2")==1 && noteIndex(@"note-3")==0 && [captures[0][@"text"] isEqual:@"D"]);
  inboxChanged = nil;
  assert([NSFileManager.defaultManager removeItemAtURL:file error:nil]);
  inboxFile=nil;
  assert(addCapture(@"No storage") && captures.count==3);

  // Text for the device is plain, and a user's own design is checked before it is used.
  assert([plainText(@"“Café” — next…") isEqual:@"\"Cafe\" - next..."]);
  assert([plainText(@"Claude · waiting") isEqual:@"Claude - waiting"] && [plainText(@"🚀") isEqual:@"?"]);
  assert(plainText([@"" stringByPaddingToLength:200 withString:@"…" startingAtIndex:0]).length==160);
  NSURL *folder = [NSURL fileURLWithPath:[NSTemporaryDirectory() stringByAppendingPathComponent:NSUUID.UUID.UUIDString] isDirectory:YES];
  assert([NSFileManager.defaultManager createDirectoryAtURL:folder withIntermediateDirectories:YES attributes:nil error:nil]);
  NSURL *design = [folder URLByAppendingPathComponent:@"screen.cjs"];
  auto build = ^NSData *(NSString *code, NSString **problem) {
    assert([code writeToURL:design atomically:YES encoding:NSUTF8StringEncoding error:nil]);
    return compileDesign(design,folder,nil,problem);
  };
  NSString *problem = nil;
  NSData *small = build(@"module.exports=({w,h,page,text,hit})=>{page('home','#102030');text(0,40,w,'{clock}',48,'#ffffff','center');hit(0,0,w,h,'timer')}",&problem);
  assert(small && !problem && encodeDesign(small,&problem));
  for (NSString *bad in @[@"module.exports=()=>{throw Error('no')}", @"module.exports=3", @"not code (", @"module.exports=({page})=>page('away','#000000')",
      @"require('node:fs')", @"require('../secret.cjs')", @"module.exports=({page,text})=>{page('home','#000000');text(0,0,900,'x',14,'#ffffff')}"]) {
    problem = nil;
    assert(!build(bad,&problem) && problem.length);
  }
  // Every number of notes fits, with awkward text, a chosen note and agents.
  NSURL *notesFile = [folder URLByAppendingPathComponent:@"inbox.json"], *own = [NSBundle.mainBundle.resourceURL URLByAppendingPathComponent:@"design/screen.cjs"];
  NSArray *awkward = @[@"Short",@"{clock} {oops}",@"🚀",[@"" stringByPaddingToLength:160 withString:@"W" startingAtIndex:0],[@"" stringByPaddingToLength:159 withString:@"a " startingAtIndex:0]];
  NSData *previous = nil;
  for (int n : {0,1,2,3,4,7,8,15,40}) {
    NSMutableArray *rows = [NSMutableArray array];
    for (int i=0;i<n;i++) [rows addObject:@{@"text":awkward[i%5],@"done":@(i%11==10),@"at":@(1.7e9-i*40000),@"now":@(i==1)}];
    if (n>3) [rows insertObject:@{@"text":@"Claude Code · waiting · Can this go live?",@"done":@NO,@"slateAgent":@"Claude Code",@"at":@1.7e9} atIndex:0];
    assert([[NSJSONSerialization dataWithJSONObject:rows options:0 error:nil] writeToURL:notesFile atomically:YES]);
    problem = nil;
    NSData *json = compileDesign(own,folder,nil,&problem);
    if (!json) NSLog(@"%d notes: %@",n,problem);
    assert(json && encodeDesign(json,&problem) && renderLayout(json,false));
    NSString *text = [[NSString alloc] initWithData:json encoding:NSUTF8StringEncoding];
    assert([text containsString:@"Needs you"]==(n>3) && [text containsString:@"toggle:design-"]);
    // Only the version already on the device is refreshed.
    NSURL *request = [folder URLByAppendingPathComponent:@"layout.request"];
    if (previous) assert(refreshDevice(json,folder) && !refreshDevice(json,folder));
    else assert(!refreshDevice(json,folder) && requestDesign(encodeDesign(json,nil),folder));
    if (n==40) {
      assert(requestDesign(encodeDesign(nil,nil),folder) && !refreshDevice(json,folder));
      assert([NSData dataWithContentsOfURL:request].length==17);
    }
    previous = json;
  }
  // The display's own name heads the screen, however long or unusual it is.
  for (NSString *name in @[@"Zoë’s Touchstone",[@"" stringByPaddingToLength:40 withString:@"W" startingAtIndex:0],@""]) {
    [name writeToURL:[folder URLByAppendingPathComponent:@"name.txt"] atomically:YES encoding:NSUTF8StringEncoding error:nil];
    NSData *json = compileDesign(own,folder,nil,&problem);
    assert(json && encodeDesign(json,&problem));
    NSString *text = [[NSString alloc] initWithData:json encoding:NSUTF8StringEncoding];
    if ([name hasPrefix:@"Zo"]) assert([text containsString:@"Zoe's Touchstone"]);
    if (!name.length) assert([text containsString:@"\"value\":\"Touchstone\""]);
  }
  // Plugging in a device offers to connect it, once, unless it joins by itself.
  Offer fresh, known, joined;
  assert(!fresh.due(true,false,false,10) && fresh.due(true,false,false,11) && !fresh.due(true,false,false,60));
  assert(!fresh.due(false,false,false,61) && !fresh.due(true,false,false,62) && fresh.due(true,false,false,63));
  assert(!known.due(true,false,true,10) && !known.due(true,false,true,20) && known.due(true,false,true,25));
  assert(!joined.due(true,false,true,10) && !joined.due(true,true,true,16) && !joined.due(true,false,true,90));
  NSArray *choices = networkChoices(@"Home",@[@"Cabin",@"Home"],@[@"Cafe",@"Cabin",@"Home"]), *expected = @[@"Home",@"Cabin",@"Cafe"];
  assert([choices isEqual:expected]);
  choices = networkChoices(nil,@[],@[]);
  assert(!choices.count);
  // The key is made once, private to this user.
  NSString *key = pairKey(folder,true);
  assert(key.length==64 && [pairKey(folder,true) isEqual:key]);
  assert([[NSFileManager.defaultManager attributesOfItemAtPath:[folder URLByAppendingPathComponent:@"pair.key"].path error:nil] filePosixPermissions]==0600);
  assert([NSFileManager.defaultManager removeItemAtURL:folder error:nil]);
  puts("All Touchstone tests passed");
}
