using System.Text;
using System.Text.Json;

namespace IAGrim.UI.Controller {
    /// <summary>Protocol-v2 discovery boundary. No native reader or transport is qualified yet.</summary>
    internal sealed class LiveIntegrationRelay {
        private readonly string _session = Guid.NewGuid().ToString("D");
        private readonly HashSet<string> _seen = new(StringComparer.Ordinal);
        private readonly Dictionary<string,long> _ages=new(StringComparer.Ordinal);
        private readonly Func<byte[],byte[]>? _forward;
        public LiveIntegrationRelay(Func<byte[],byte[]>? forward=null) { _forward=forward; }
        private static readonly Dictionary<string, string> Schemas = new() {
            ["character"] = "877faf97704edc2efe6413d5b7013aa0d4ac7a40444f300d7ef4f8b8980acfad",
            ["context"] = "be9315288c45987a2199863d4df442effdded22b0799b7a2aad55b2623d323ec",
            ["equipment"] = "a8cfa7f8ac44de475fa226fb0c25be94103941f91e6db08927884df029a02d9a",
            ["inventory"] = "0507a5b349f0955931b80e93175b70a7bbbe00cb926d1e406da5c5788fe8dc56",
            ["vendor"] = "d0892d6ad8938bdc0f43790dbfe0d180f24c34632a2a9778e12550e00e36ad70"
        };

        public string Handle(string json, long now) {
            string id = Guid.Empty.ToString("D");
            try {
                if (Encoding.UTF8.GetByteCount(json) > 65536) return Failure(id, "invalid_schema");
                using var document = JsonDocument.Parse(json, new JsonDocumentOptions { MaxDepth = 16 });
                var root = document.RootElement;
                if (root.ValueKind != JsonValueKind.Object) return Failure(id, "invalid_schema");
                var names = root.EnumerateObject().Select(p => p.Name).ToArray();
                if (names.Length != names.Distinct(StringComparer.Ordinal).Count()) return Failure(id, "invalid_schema");
                if (!root.TryGetProperty("requestId", out var requestId) ||
                    requestId.ValueKind != JsonValueKind.String ||
                    !Guid.TryParseExact(requestId.GetString(), "D", out var guid) || guid == Guid.Empty)
                    return Failure(id, "invalid_schema");
                id = guid.ToString("D");
                if (requestId.GetString() != id) return Failure(id, "invalid_schema");
                if (!root.TryGetProperty("protocol", out var protocol) || !protocol.TryGetInt32(out var version) || version != 2)
                    return Failure(id, "protocol_mismatch");
                if (!root.TryGetProperty("createdAtMs", out var created) || !created.TryGetInt64(out var at) ||
                    at < 0 || now < at || now - at > 2000) return Failure(id, "stale");
                if (!root.TryGetProperty("verb", out var verb) || verb.ValueKind != JsonValueKind.String)
                    return Failure(id, "invalid_schema");
                byte[]? packet=null;
                if(_forward!=null)packet=Packet(root,id,at,verb.GetString()!);
                else {
                    if (verb.GetString() != "discover") return Failure(id, "unsupported_capability");
                    if (!names.Order().SequenceEqual(new[] { "createdAtMs", "protocol", "requestId", "verb" }.Order()))return Failure(id,"invalid_schema");
                }
                foreach(var expired in _ages.Where(pair=>now>=pair.Value&&now-pair.Value>2000).Select(pair=>pair.Key).ToArray()){
                    _seen.Remove(expired);_ages.Remove(expired);
                }
                if (_seen.Contains(id)) return Failure(id, "replay");
                if (_seen.Count >= 64) return Failure(id, "backpressure");
                _seen.Add(id);_ages[id]=at;
                if(packet!=null){
                    byte[] raw=_forward!(packet);
                    if(raw.Length>65536)return Failure(id,"invalid_response");
                    using var response=JsonDocument.Parse(raw,new JsonDocumentOptions{MaxDepth=16});
                    var value=response.RootElement;Unique(value);
                    if(value.ValueKind!=JsonValueKind.Object||value.GetProperty("protocol").GetInt32()!=2||
                        value.GetProperty("requestId").GetString()!=id)return Failure(id,"invalid_response");
                    bool ok=value.GetProperty("ok").GetBoolean();
                    if(!value.EnumerateObject().Select(p=>p.Name).Order().SequenceEqual(new[]{"protocol","requestId","ok",ok?"result":"error"}.Order()))return Failure(id,"invalid_response");
                    return Encoding.UTF8.GetString(raw);
                }
                return JsonSerializer.Serialize(new {
                    protocol = 2, requestId = id, ok = true,
                    result = new {
                        protocolMin = 2, protocolMax = 2, hookBuild = "protocol-v2-skeleton",
                        gameBuild = "unqualified", sessionId = _session, schemaHashes = Schemas,
                        limits = new { maxPayloadBytes = 65536, maxItems = 256, maxSubscriptions = 4,
                            maxQueuedEvents = 8, minIntervalMs = 250, maxAgeMs = 2000 },
                        capabilities = Schemas.Keys.Select(domain => new {
                            id = domain, available = false, reason = "unproven_symbols_and_build",
                            verbs = Array.Empty<string>(), authorization = "read_only"
                        }).ToArray()
                    }
                });
            }
            catch(RelayFailure error){return Failure(id,error.Code);}
            catch(TimeoutException){return Failure(id,"timeout");}
            catch(IOException){return Failure(id,"not_ready");}
            catch(UnauthorizedAccessException){return Failure(id,"not_ready");}
            catch (Exception error) when (error is JsonException || error is InvalidOperationException || error is FormatException || error is KeyNotFoundException || error is OverflowException) {
                return Failure(id, "invalid_schema");
            }
        }

        private sealed class RelayFailure(string code):Exception {public string Code{get;}=code;}
        private static void Unique(JsonElement value){
            if(value.ValueKind==JsonValueKind.Object){var seen=new HashSet<string>(StringComparer.Ordinal);foreach(var field in value.EnumerateObject()){
                if(!seen.Add(field.Name))throw new RelayFailure("invalid_schema");Unique(field.Value);}}
            else if(value.ValueKind==JsonValueKind.Array)foreach(var child in value.EnumerateArray())Unique(child);
        }
        private static byte[] Packet(JsonElement root,string id,long at,string verb){
            Unique(root);string[] verbs={"discover","negotiate","snapshot","subscribe","poll","resync","invoke"};
            string[] domains={"character","context","equipment","inventory","vendor"};
            int code=Array.IndexOf(verbs,verb);if(code<0)throw new RelayFailure("unsupported_capability");
            var expected=new List<string>{"protocol","requestId","createdAtMs","verb"};
            string session="",snapshot="";int domain=1,interval=250,page=0;var hashes=new string[5];
            if(code!=0){expected.Add("sessionId");session=root.GetProperty("sessionId").GetString()!;
                if(!Guid.TryParseExact(session,"D",out var guid)||guid==Guid.Empty||guid.ToString("D")!=session)throw new RelayFailure("invalid_schema");}
            if(code==1){expected.Add("schemaHashes");var input=root.GetProperty("schemaHashes");
                if(input.ValueKind!=JsonValueKind.Object||!input.EnumerateObject().Select(p=>p.Name).Order().SequenceEqual(domains.Order()))throw new RelayFailure("invalid_schema");
                for(int i=0;i<5;i++){var hash=input.GetProperty(domains[i]);
                    if(hash.ValueKind!=JsonValueKind.String)throw new RelayFailure("invalid_schema");
                    hashes[i]=hash.GetString()!;
                    if(hashes[i].Length!=64||hashes[i].Any(c=>!((c>='0'&&c<='9')||(c>='a'&&c<='f'))))throw new RelayFailure("invalid_schema");}}
            if(code==2||code==3||code==5){expected.Add("domain");domain=Array.IndexOf(domains,root.GetProperty("domain").GetString());
                if(domain<0)throw new RelayFailure("unsupported_capability");}
            if(code==3){expected.Add("intervalMs");interval=root.GetProperty("intervalMs").GetInt32();if(interval<250||interval>60000)throw new RelayFailure("rate_limit");}
            if(root.TryGetProperty("pageIndex",out var pageValue)||root.TryGetProperty("snapshotId",out _)){
                if((code!=2&&code!=5)||domain!=3)throw new RelayFailure("invalid_schema");
                expected.Add("pageIndex");expected.Add("snapshotId");page=pageValue.GetInt32();snapshot=root.GetProperty("snapshotId").GetString()!;
                if(page<1||page>15||!Guid.TryParseExact(snapshot,"D",out var token)||token==Guid.Empty||token.ToString("D")!=snapshot)throw new RelayFailure("invalid_schema");
            }
            string action="",idempotency="",payload="";long generation=0;
            if(code==6){expected.AddRange(new[]{"action","idempotencyKey","expectedGeneration","payload"});
                action=root.GetProperty("action").GetString()!;idempotency=root.GetProperty("idempotencyKey").GetString()!;
                generation=root.GetProperty("expectedGeneration").GetInt64();payload=root.GetProperty("payload").GetRawText();
                if(action.Length<1||action.Length>64||action.Any(c=>!((c>='a'&&c<='z')||(c>='0'&&c<='9')||c=='.'||c=='_'||c=='-'))||
                   !Guid.TryParseExact(idempotency,"D",out var key)||key==Guid.Empty||key.ToString("D")!=idempotency||generation<1||Encoding.UTF8.GetByteCount(payload)>4096)
                    throw new RelayFailure("invalid_schema");}
            if(!root.EnumerateObject().Select(p=>p.Name).Order().SequenceEqual(expected.Order()))throw new RelayFailure("invalid_schema");
            using var output=new MemoryStream();using var writer=new BinaryWriter(output,Encoding.ASCII,true);
            void Fixed(string text,int length){var bytes=Encoding.ASCII.GetBytes(text);if(bytes.Length>=length)throw new RelayFailure("invalid_schema");writer.Write(bytes);writer.Write(new byte[length-bytes.Length]);}
            writer.Write(Encoding.ASCII.GetBytes("GDLIVE2\0"));writer.Write(2u);writer.Write((uint)code);writer.Write((uint)domain);writer.Write((uint)interval);writer.Write(at);
            Fixed(id,37);Fixed(session,37);for(int i=0;i<5;i++)Fixed(hashes[i]??"",65);
            writer.Write((uint)page);Fixed(snapshot,37);
            Fixed(action,65);Fixed(idempotency,37);writer.Write((ulong)generation);
            var payloadBytes=Encoding.UTF8.GetBytes(payload);writer.Write((uint)payloadBytes.Length);writer.Write(payloadBytes);writer.Write(new byte[4097-payloadBytes.Length]);
            return output.ToArray();
        }

        private static string Failure(string id, string code) => JsonSerializer.Serialize(new {
            protocol = 2, requestId = id, ok = false, error = new { code }
        });
    }
}
