"""Deposit materials before sorting the character's bags on each inventory opening."""
import hashlib
import time

from inventory_window import current_inventory
from stash_open import BRIDGE, Bridge, backup

MODULES = {
    "GdiaPlayerDeposit.dll": "player-deposit",
    "GdiaBagNotes2.dll": "lore-notes",
    "GdiaSortMain.dll": "sort-main-bag",
    "GdiaMultiSort.dll": "sort-side-bag",
}


def arrange(bridge):
    backup()
    for action in ("player.deposit_reagents", "inventory.read_notes", "inventory.sort_main", "inventory.sort_side"):
        print(action, bridge.invoke(action), flush=True)


def main():
    connection = None
    previous = None
    session = None
    while True:
        try:
            visible = current_inventory()
            if visible is not None and visible != previous:
                if visible:
                    connection = Bridge()
                    if not connection.refresh():
                        previous = False
                        continue
                    key = (connection.session, connection.context["characterId"])
                    if session != key:
                        for filename in MODULES:
                            digest = hashlib.sha256((BRIDGE/"modules"/filename).read_bytes()).hexdigest()
                            try:
                                connection.invoke("agent.load_module", {"file":filename,"sha256":digest})
                            except RuntimeError as exc:
                                # Already resident modules may reject a second load.
                                if str(exc) != "agent.load_module rejected":
                                    raise
                        session = key
                    previous = visible
                    arrange(connection)
                else:
                    previous = visible
        except Exception as exc:
            print("inventory watcher:", str(exc), flush=True)
        finally:
            time.sleep(1)


if __name__ == "__main__":
    main()
