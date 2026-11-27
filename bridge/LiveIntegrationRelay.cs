using System.Text;
using System.Text.Json;

namespace IAGrim.UI.Controller {
    /// <summary>Protocol-v2 discovery boundary. No native reader or transport is qualified yet.</summary>
    internal sealed class LiveIntegrationRelay {
        private readonly string _session = Guid.NewGuid().ToString("D");
        private readonly HashSet<string> _seen = new(StringComparer.Ordinal);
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
                // This skeleton accepts discovery only; no other verb reaches any game API.
                if (verb.GetString() != "discover") return Failure(id, "unsupported_capability");
                if (!names.Order().SequenceEqual(new[] { "createdAtMs", "protocol", "requestId", "verb" }.Order()))
                    return Failure(id, "invalid_schema");
                if (_seen.Contains(id)) return Failure(id, "replay");
                if (_seen.Count >= 64) return Failure(id, "backpressure");
                _seen.Add(id);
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
            catch (Exception error) when (error is JsonException || error is InvalidOperationException || error is FormatException) {
                return Failure(id, "invalid_schema");
            }
        }

        private static string Failure(string id, string code) => JsonSerializer.Serialize(new {
            protocol = 2, requestId = id, ok = false, error = new { code }
        });
    }
}
