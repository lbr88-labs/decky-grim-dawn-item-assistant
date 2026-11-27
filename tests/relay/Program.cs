using System.Text.Json;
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
Console.WriteLine("relay: all assertions passed");
