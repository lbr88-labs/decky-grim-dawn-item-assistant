import { ButtonItem, PanelSection, PanelSectionRow } from "@decky/ui";
import { useState } from "react";

export type GuidanceResult = { ok: boolean; error?: { code: string }; result?: {
  profile: string; policyHash: string; actionable: false;
  items: { itemId: string; name: string; classification: string; reasons: string[] }[];
} };

export function PolicyGuidance({ read }: { read: () => Promise<GuidanceResult> }) {
  const [result, setResult] = useState<GuidanceResult | null>(null);
  const [busy, setBusy] = useState(false);
  const refresh = async () => {
    setBusy(true);
    setResult(null);
    try { setResult(await read()); }
    catch { setResult({ ok: false, error: { code: "not_ready" } }); }
    finally { setBusy(false); }
  };
  return <PanelSection title="Pet Cabalist inventory guidance">
    <PanelSectionRow><ButtonItem disabled={busy} onClick={() => void refresh()}>
      {busy ? "Reading guidance…" : "Review inventory guidance"}
    </ButtonItem></PanelSectionRow>
    {result?.ok && result.result ? <>
      <PanelSectionRow><div>Suggestions only. Review every item before any future vendor action.</div></PanelSectionRow>
      {result.result.items.map((item) => <PanelSectionRow key={item.itemId}><div>
        <div>{item.name} · {item.classification}</div>
        <div style={{ opacity: 0.75 }}>{item.reasons.map((reason) => reason.replace(/_/g, " ")).join(" · ")}</div>
      </div></PanelSectionRow>)}
      {!result.result.items.length ? <PanelSectionRow>No inventory items to review.</PanelSectionRow> : null}
    </> : result ? <PanelSectionRow>
      Inventory guidance is unavailable until complete live telemetry is qualified.
    </PanelSectionRow> : null}
  </PanelSection>;
}
