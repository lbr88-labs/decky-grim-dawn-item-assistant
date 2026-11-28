import { cleanup, fireEvent, render, screen } from "@testing-library/react";
import { afterEach, expect, test, vi } from "vitest";

vi.mock("@decky/ui", () => ({
  ButtonItem: ({ children, onClick, disabled }: any) => <button onClick={onClick} disabled={disabled}>{children}</button>,
  PanelSection: ({ children }: any) => <section>{children}</section>,
  PanelSectionRow: ({ children }: any) => <div>{children}</div>,
}));

afterEach(cleanup);

test("guidance requests an explicit read and explains unavailable telemetry", async () => {
  const { PolicyGuidance } = await import("../src/PolicyGuidance");
  const read = vi.fn().mockResolvedValue({ ok: false, error: { code: "not_ready" } });
  render(<PolicyGuidance read={read} />);
  expect(read).not.toHaveBeenCalled();
  fireEvent.click(screen.getByRole("button", { name: "Review inventory guidance" }));
  await screen.findByText("Inventory guidance is unavailable until complete live telemetry is qualified.");
  expect(read).toHaveBeenCalledTimes(1);
});

test("guidance displays classifications and reasons with no action controls", async () => {
  const { PolicyGuidance } = await import("../src/PolicyGuidance");
  const read = vi.fn().mockResolvedValue({ ok: true, result: { actionable: false, policyHash: "hash", profile: "pet_cabalist",
    items: [{ itemId: "id", name: "Fixture armor", classification: "sell-candidate", reasons: ["excess_exact_copy"] }] } });
  render(<PolicyGuidance read={read} />);
  fireEvent.click(screen.getByRole("button", { name: "Review inventory guidance" }));
  await screen.findByText("Fixture armor · sell-candidate");
  screen.getByText("excess exact copy");
  screen.getByText("Suggestions only. Review every item before any future vendor action.");
  expect(screen.getAllByRole("button")).toHaveLength(1);
});
