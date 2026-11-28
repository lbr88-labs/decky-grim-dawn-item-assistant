using System.Text.Json;
using System.Text;
using IAGrim.UI.Controller;

static void Require(bool condition) { if (!condition) throw new Exception("relay assertion failed"); }
static string Request(string verb, string? id = null, long at = 1000) =>
    JsonSerializer.Serialize(new { protocol = 2, requestId = id ?? Guid.NewGuid().ToString("D"), createdAtMs = at, verb });
static JsonElement Parse(string value) => JsonDocument.Parse(value).RootElement.Clone();

var relay = new LiveIntegrationRelay();
if (args.Contains("--manifest")) {
    Console.WriteLine(relay.Handle(Request("discover"), 1000));
    return;
}
string request = Request("discover");
var discovery = Parse(relay.Handle(request, 1000));
Require(discovery.GetProperty("ok").GetBoolean());
Require(discovery.GetProperty("result").GetProperty("capabilities").EnumerateArray().All(
    c => !c.GetProperty("available").GetBoolean() && c.GetProperty("verbs").GetArrayLength() == 0));
Require(Parse(relay.Handle(request, 1000)).GetProperty("error").GetProperty("code").GetString() == "replay");
Require(Parse(relay.Handle(Request("sell"), 1000)).GetProperty("error").GetProperty("code").GetString() == "unsupported_capability");
Require(Parse(relay.Handle(Request("discover", at: -5000), 1000)).GetProperty("error").GetProperty("code").GetString() == "stale");
Require(Parse(relay.Handle(request.Replace("\"protocol\":2", "\"protocol\":2,\"protocol\":2"), 1000))
    .GetProperty("error").GetProperty("code").GetString() == "invalid_schema");
Require(Parse(relay.Handle(new string('x', 65537), 1000)).GetProperty("error").GetProperty("code").GetString() == "invalid_schema");
int forwarded=0;
var live = new LiveIntegrationRelay(packet => {
    Require(packet.Length==4683&&Encoding.ASCII.GetString(packet,0,7)=="GDLIVE2");
    Require(BitConverter.ToUInt32(packet,12)==2&&BitConverter.ToUInt32(packet,16)==3);
    Require(BitConverter.ToInt64(packet,24)==1000);
    string id=Encoding.ASCII.GetString(packet,32,36);forwarded++;
    return Encoding.UTF8.GetBytes(JsonSerializer.Serialize(new {protocol=2,requestId=id,ok=false,error=new {code="not_ready"}}));
});
var liveRequest=JsonSerializer.Serialize(new {protocol=2,requestId=Guid.NewGuid().ToString("D"),createdAtMs=1000,
    verb="snapshot",sessionId=Guid.NewGuid().ToString("D"),domain="inventory"});
Require(Parse(live.Handle(liveRequest,1000)).GetProperty("error").GetProperty("code").GetString()=="not_ready"&&forwarded==1);
Require(Parse(live.Handle(liveRequest,1000)).GetProperty("error").GetProperty("code").GetString()=="replay"&&forwarded==1);
Require(Parse(live.Handle(liveRequest.Replace("\"inventory\"","\"shell\""),1000)).GetProperty("error").GetProperty("code").GetString()=="unsupported_capability"&&forwarded==1);
var paged=new LiveIntegrationRelay(packet=>{
    Require(packet.Length==4683&&BitConverter.ToUInt32(packet,431)==15);
    Require(Encoding.ASCII.GetString(packet,435,36)=="33333333-3333-3333-3333-333333333333");
    string id=Encoding.ASCII.GetString(packet,32,36);
    return Encoding.UTF8.GetBytes(JsonSerializer.Serialize(new {protocol=2,requestId=id,ok=false,error=new {code="resync_required"}}));
});
var pageRequest=JsonSerializer.Serialize(new{protocol=2,requestId=Guid.NewGuid().ToString("D"),createdAtMs=1000,verb="snapshot",
    sessionId=Guid.NewGuid().ToString("D"),domain="inventory",pageIndex=15,snapshotId="33333333-3333-3333-3333-333333333333"});
Require(Parse(paged.Handle(pageRequest,1000)).GetProperty("error").GetProperty("code").GetString()=="resync_required");
var invoked=new LiveIntegrationRelay(packet=>{
    Require(packet.Length==4683&&BitConverter.ToUInt32(packet,12)==6);
    Require(Encoding.ASCII.GetString(packet,472,65).TrimEnd('\0')=="test.echo");
    Require(BitConverter.ToUInt64(packet,574)==7&&BitConverter.ToUInt32(packet,582)==11);
    Require(Encoding.UTF8.GetString(packet,586,11)=="{\"x\":true}");
    string id=Encoding.ASCII.GetString(packet,32,36);
    return Encoding.UTF8.GetBytes(JsonSerializer.Serialize(new{protocol=2,requestId=id,ok=true,result=new{outcome="applied",payload=new{x=true}}}));
});
var invokeRequest=JsonSerializer.Serialize(new{protocol=2,requestId=Guid.NewGuid().ToString("D"),createdAtMs=1000,verb="invoke",
    sessionId=Guid.NewGuid().ToString("D"),action="test.echo",idempotencyKey=Guid.NewGuid().ToString("D"),expectedGeneration=7,payload=new{x=true}});
Require(Parse(invoked.Handle(invokeRequest,1000)).GetProperty("result").GetProperty("outcome").GetString()=="applied");
foreach(object? badHash in new object?[]{null,17,true,new object[0],new {value="bad"}}){
    var hashes=new Dictionary<string,object?>{{"character",badHash},{"context",new string('a',64)},{"equipment",new string('a',64)},{"inventory",new string('a',64)},{"vendor",new string('a',64)}};
    var malformed=JsonSerializer.Serialize(new{protocol=2,requestId=Guid.NewGuid().ToString("D"),createdAtMs=1000,verb="negotiate",sessionId=Guid.NewGuid().ToString("D"),schemaHashes=hashes});
    Require(Parse(live.Handle(malformed,1000)).GetProperty("error").GetProperty("code").GetString()=="invalid_schema");
}
using(var directory=new TemporaryDirectory()) {
    var server=new LiveIntegrationFileServer(directory.Path,packet=>{
        string id=Encoding.ASCII.GetString(packet,32,36);
        return Encoding.UTF8.GetBytes(JsonSerializer.Serialize(new {protocol=2,requestId=id,ok=false,error=new {code="not_ready"}}));
    });
    var id=Guid.NewGuid().ToString("D");var path=System.IO.Path.Combine(directory.Path,"requests",id+".json");
    LivePrivateFiles.WriteAtomic(path,Encoding.UTF8.GetBytes(Request("discover",id)));
    Require(server.PollOnce(1000)==1&&!File.Exists(path));
    var response=System.IO.Path.Combine(directory.Path,"responses",id+".json");
    Require(Parse(Encoding.UTF8.GetString(LivePrivateFiles.Read(response,65536))).GetProperty("requestId").GetString()==id);
    if(!OperatingSystem.IsWindows())Require((File.GetUnixFileMode(response)&(UnixFileMode)0x3f)==0);
    string badId=Guid.NewGuid().ToString("D");
    var nullHashes=new Dictionary<string,object?>{{"character",null},{"context",null},{"equipment",null},{"inventory",null},{"vendor",null}};
    var badRequest=JsonSerializer.Serialize(new{protocol=2,requestId=badId,createdAtMs=1000,verb="negotiate",sessionId=Guid.NewGuid().ToString("D"),schemaHashes=nullHashes});
    LivePrivateFiles.WriteAtomic(System.IO.Path.Combine(directory.Path,"requests",badId+".json"),Encoding.UTF8.GetBytes(badRequest));
    Require(server.PollOnce(1000)==1);
    Require(Parse(Encoding.UTF8.GetString(LivePrivateFiles.Read(System.IO.Path.Combine(directory.Path,"responses",badId+".json"),65536))).GetProperty("error").GetProperty("code").GetString()=="invalid_schema");
    string healthyId=Guid.NewGuid().ToString("D");LivePrivateFiles.WriteAtomic(System.IO.Path.Combine(directory.Path,"requests",healthyId+".json"),Encoding.UTF8.GetBytes(Request("discover",healthyId)));
    Require(server.PollOnce(1000)==1);
    Require(Parse(Encoding.UTF8.GetString(LivePrivateFiles.Read(System.IO.Path.Combine(directory.Path,"responses",healthyId+".json"),65536))).GetProperty("error").GetProperty("code").GetString()=="not_ready");
    LivePrivateFiles.RequireDirectory(directory.Path);
    if(OperatingSystem.IsWindows()){
        var unsafeFile=System.IO.Path.Combine(directory.Path,"requests",Guid.NewGuid().ToString("D")+".json");
        LivePrivateFiles.WriteAtomic(unsafeFile,Encoding.UTF8.GetBytes(Request("discover",System.IO.Path.GetFileNameWithoutExtension(unsafeFile))));
        SecurityFixtures.MakePermissive(unsafeFile);
        bool refused=false;try{LivePrivateFiles.Read(unsafeFile,65536);}catch(IOException){refused=true;}Require(refused);
        Require(server.PollOnce(1000)==0);
        var requests=System.IO.Path.Combine(directory.Path,"requests");SecurityFixtures.MakePermissive(requests);
        refused=false;try{server.PollOnce(1000);}catch(IOException){refused=true;}Require(refused);
    }else{
        File.SetUnixFileMode(System.IO.Path.Combine(directory.Path,"requests"),UnixFileMode.UserRead|UnixFileMode.UserWrite|UnixFileMode.UserExecute|UnixFileMode.OtherRead);
        bool refused=false;try{server.PollOnce(1000);}catch(IOException){refused=true;}Require(refused);
    }
}
if(OperatingSystem.IsWindows())using(var directory=new TemporaryDirectory()){
    Directory.CreateDirectory(directory.Path);SecurityFixtures.MakePermissive(directory.Path);
    bool refused=false;try{using var server=new LiveIntegrationFileServer(directory.Path);}catch(IOException){refused=true;}Require(refused);
}
Console.WriteLine("relay: all assertions passed");

sealed class TemporaryDirectory:IDisposable {
    public string Path{get;}=System.IO.Path.Combine(System.IO.Path.GetTempPath(),"gdia-relay-"+Guid.NewGuid().ToString("N"));
    public void Dispose(){if(Directory.Exists(Path))Directory.Delete(Path,true);}
}
