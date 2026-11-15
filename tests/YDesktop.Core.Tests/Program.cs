using System.Text.Json;
using YDesktop.Core;

string output = Path.GetFullPath(args.FirstOrDefault() ?? ".artifacts/test-results");
string workspace = Directory.GetCurrentDirectory();
if (!File.Exists(Path.Combine(workspace,"CODEX_DESKTOP_M1_R1_START.txt")) ||
    !output.StartsWith(workspace + Path.DirectorySeparatorChar,StringComparison.OrdinalIgnoreCase))
    throw new InvalidOperationException("Test output must be inside the project; run scripts/Test.ps1.");
Directory.CreateDirectory(output);
string run = Path.Combine(output,DateTime.UtcNow.ToString("yyyyMMdd-HHmmss-ffff"));
Directory.CreateDirectory(run);
var results=new List<object>();int failures=0;
void Check(bool condition,string message){if(!condition)throw new InvalidOperationException(message);}
void Test(string name,Action action)
{
    try{action();results.Add(new{name,status="passed"});Console.WriteLine("PASS "+name);}
    catch(Exception ex){failures++;results.Add(new{name,status="failed",error=ex.Message});Console.WriteLine("FAIL "+name+": "+ex.Message);}
}
Test("catalog-is-synthetic-without-launch-path",()=>
{
    Check(DemoCatalog.Entries.All(e=>e.IsSynthetic),"Non-synthetic entry leaked into R1.");
    Check(typeof(DemoEntry).GetProperties().All(p=>p.Name is not ("Path" or "Command" or "Arguments")),"Launch capability leaked into demo type.");
});
Test("unique-stable-demo-identities",()=>Check(DemoCatalog.Entries.Select(e=>e.Id).Distinct().Count()==DemoCatalog.Entries.Count,"Duplicate IDs."));
Test("chinese-search",()=>Check(DemoCatalog.Search("笔记").Single().Id=="notes","Chinese matching failed."));
Test("english-case-search",()=>Check(DemoCatalog.Search("NOTES").Single().Id=="notes","English matching failed."));
Test("unicode-width-normalization",()=>Check(DemoCatalog.Search("Ｎｏｔｅｓ").Single().Id=="notes","Full-width query failed."));
Test("empty-query-and-category",()=>Check(DemoCatalog.Search(" ","focus").All(e=>e.Group=="focus")&&DemoCatalog.Search().Count==12,"Category/empty query mismatch."));
Test("unmatched-query",()=>Check(DemoCatalog.Search("not-a-real-app-739").Count==0,"Incorrect empty result."));
Test("persist-theme-language-order-and-layout",()=>
{
    var store=new ProfileStore(Path.Combine(run,"roundtrip"));
    var profile=new PreviewProfile{Theme="light",Language="en-US",Favorites=["canvas","notes"],WidgetOffsets=new(){["clock"]=new(-25.5,42)}};
    store.Save(profile);var loaded=store.Load();
    Check(loaded.Status=="loaded"&&loaded.Profile.Theme=="light"&&loaded.Profile.Language=="en-US","State missing.");
    Check(loaded.Profile.Favorites.SequenceEqual(profile.Favorites)&&loaded.Profile.WidgetOffsets["clock"].X==-25.5,"Layout/order missing.");
});
Test("corrupt-profile-is-preserved",()=>
{
    string directory=Path.Combine(run,"corrupt");Directory.CreateDirectory(directory);string file=Path.Combine(directory,"profile.json");File.WriteAllText(file,"{broken");
    Check(new ProfileStore(directory).Load().Status=="invalid-preserved","Corruption not reported.");Check(File.ReadAllText(file)=="{broken","Corrupt file overwritten.");
});
Test("future-schema-is-preserved",()=>
{
    string directory=Path.Combine(run,"future");Directory.CreateDirectory(directory);string file=Path.Combine(directory,"profile.json");File.WriteAllText(file,"{\"SchemaVersion\":99}");
    Check(new ProfileStore(directory).Load().Status=="invalid-preserved","Future schema accepted.");Check(File.ReadAllText(file).Contains("99"),"Future schema overwritten.");
});
Test("invalid-save-leaves-valid-profile-intact",()=>
{
    var store=new ProfileStore(Path.Combine(run,"invalid-save"));store.Save(new());bool rejected=false;
    try{store.Save(new PreviewProfile{Favorites=["notes","notes"]});}catch(InvalidDataException){rejected=true;}
    Check(rejected&&store.Load().Profile.Favorites.Length==4,"Validation corrupted valid state.");
});
Test("no-desktop-file-mutation",()=>
{
    string file=Path.Combine(run,"user-file.txt");File.WriteAllText(file,"User data remains in place.");var bytes=File.ReadAllBytes(file);
    var store=new ProfileStore(Path.Combine(run,"profile-only"));store.Save(new PreviewProfile{Favorites=["notes"]});
    Check(File.ReadAllBytes(file).SequenceEqual(bytes),"Unrelated file changed.");
});
Test("negative-monitor-and-mixed-scale-layout",()=>
{
    var work=new Area(-1920,80,1920,1000);var dock=LayoutMath.Dock(work,1.5);var pad=LayoutMath.Launchpad(work,1.5);
    foreach(var window in new[]{dock,pad})Check(window.X>=work.X&&window.Y>=work.Y&&window.X+window.Width<=work.X+work.Width&&window.Y+window.Height<=work.Y+work.Height,"Window outside work area.");
});
Test("small-screen-clamp",()=>
{
    var clamped=LayoutMath.Clamp(new(-100,-100,800,700),new(0,0,320,240));Check(clamped==new Area(0,0,320,240),"Clamp failed.");
});
Test("desktop-collection-only-application-shortcuts",()=>
{
    string desktop=Path.Combine(run,"desktop");Directory.CreateDirectory(desktop);
    foreach(string file in new[]{"Notes.lnk","工具.exe","Readme.txt","Private.pdf","Shortcut.url"})File.WriteAllText(Path.Combine(desktop,file),"test");
    Directory.CreateDirectory(Path.Combine(desktop,"Nested"));File.WriteAllText(Path.Combine(desktop,"Nested","Hidden.lnk"),"test");
    var collected=DesktopCollection.Read(new[]{(desktop,"test-desktop")});
    Check(collected.Entries.Count==2&&collected.Entries.All(e=>e.Name is "Notes" or "工具"),"Non-application or recursive content was collected.");
    Check(Directory.GetFiles(desktop).Length==5&&File.ReadAllText(Path.Combine(desktop,"Private.pdf"))=="test","Original desktop content changed.");
});
Test("desktop-identity-dedupe-and-unicode-search",()=>
{
    string desktop=Path.Combine(run,"identity-desktop");Directory.CreateDirectory(desktop);string file=Path.Combine(desktop,"Ｎｏｔｅｓ 笔记.lnk");File.WriteAllText(file,"test");
    var collected=DesktopCollection.Read(new[]{(desktop,"user"),(desktop,"duplicate")});
    Check(collected.Entries.Count==1&&collected.Entries[0].Id.StartsWith("desktop:"),"Duplicate identity.");
    Check(DesktopCollection.Search(collected.Entries,"Notes").Count==1&&DesktopCollection.Search(collected.Entries,"笔记").Count==1,"Desktop Unicode matching failed.");
});
Test("glass-settings-and-real-favorites-roundtrip",()=>
{
    var store=new ProfileStore(Path.Combine(run,"glass-profile"));string id=DesktopApplication.FromPath(Path.Combine(run,"app.lnk"),"test").Id;
    store.Save(new PreviewProfile{PersistentGlass=true,DesktopFavorites=[id]});var loaded=store.Load();
    Check(loaded.Profile.PersistentGlass&&loaded.Profile.DesktopFavorites.Single()==id,"Glass/profile state missing.");
});
File.WriteAllText(Path.Combine(output,"latest.json"),JsonSerializer.Serialize(new{passed=results.Count-failures,failed=failures,results},new JsonSerializerOptions{WriteIndented=true}));
Console.WriteLine($"{results.Count-failures}/{results.Count} passed; results: {output}");
return failures==0?0:1;
