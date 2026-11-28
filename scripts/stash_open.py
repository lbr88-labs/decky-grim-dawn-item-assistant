"""Run the player's local stash rules on closed-to-open or deposit-tab edges."""
from pathlib import Path
import hashlib
import json
import shutil
import sqlite3
import sys
import tempfile
import time
import uuid

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
from backend.integration_service import IntegrationService, PrivateFileTransport

ROOT = Path.home() / ".local/share/Steam"
IA = ROOT / "steamapps/compatdata/219990/pfx/drive_c/users/steamuser/AppData/Local/EvilSoft/IAGD"
BRIDGE = IA / "decky-bridge/integration-v2"
LOCAL = Path.home() / ".local/share/grim-dawn-integration"
BACKUPS = Path.home() / ".local/share/grim-dawn-save-backups"


def backup():
    sources = list((ROOT / "userdata").glob("*/219990/remote/save"))
    if len(sources) != 1:
        raise RuntimeError("save folder ambiguous")
    def hashes(folder):
        return {p.relative_to(folder): hashlib.sha256(p.read_bytes()).hexdigest()
                for p in folder.rglob("*") if p.is_file()}
    source = sources[0]
    original = hashes(source)
    if not original:
        raise RuntimeError("empty save")
    latest = max(BACKUPS.iterdir(), key=lambda p: p.stat().st_mtime)
    if (latest / "save").is_dir() and hashes(latest / "save") == original:
        return
    dest = Path(tempfile.mkdtemp(prefix="stash-open-", dir=BACKUPS))
    shutil.copytree(source, dest / "save")
    if hashes(dest / "save") != original or hashes(source) != original:
        raise RuntimeError("save changed during backup")
    (dest / "SHA256SUMS").write_text("".join(f"{v}  ./{k}\n" for k,v in sorted(original.items())))


def route(db, item, worn, profile):
    record = item["record"]
    if not record.startswith("records/items/gear") or record in worn or item["component"] or item["augment"]:
        return None
    records = [item[k] for k in ("record","prefix","suffix") if item[k]]
    stats = []
    for r in records:
        rows = db.execute("SELECT s.Stat,s.TextValue FROM DatabaseItem_v2 b JOIN DatabaseItemStat_v2 s ON s.id_databaseitem=b.id_databaseitem WHERE b.baserecord=? COLLATE NOCASE", (r,)).fetchall()
        if not rows:
            return None
        stats.extend(rows)
    if record in profile["reserveRecords"]:
        return "build_bag"
    skills = {v for k,v in stats if k.startswith("augmentSkillName") and v}
    own = profile["masteryPaths"]
    if not skills or any("/playerclass" not in v.lower() for v in skills):
        return None
    for key,value in stats:
        if "pet" in key.lower() or any(m in (value or "").lower() for m in own):
            return None
        if key.startswith("augmentMastery") or key == "itemSkillName":
            return None
    duplicate = db.execute("SELECT 1 FROM PlayerItem WHERE baserecord=? AND coalesce(PrefixRecord,'')=? AND coalesce(SuffixRecord,'')=? AND Mod='' AND IsHardcore=0 LIMIT 1", tuple(item[k] for k in ("record","prefix","suffix"))).fetchone()
    return None if duplicate else "ia_deposit"


class Bridge:
    def __init__(self):
        self.service=IntegrationService(PrivateFileTransport(BRIDGE,timeout=2),{"steam-219990-playtest-26655545"},{"live-v2-reader-1"})
        self.session=self.service.connect()["sessionId"]
        self.context=None

    def refresh(self):
        self.context=self.service.snapshot("context")
        return self.context["data"]["worldLoaded"]

    def invoke(self,action,payload=None):
        request_key=str(uuid.uuid4())
        for attempt in range(5):
            try:
                result=self.service._exchange("invoke",action=action,idempotencyKey=request_key,payload=payload or {},sessionId=self.session,expectedGeneration=self.context["generation"])
                break
            except Exception as e:
                if str(e)!="stale" or attempt==4:
                    raise
                time.sleep(.1)
        if result.get("outcome")!="applied":
            raise RuntimeError(f"{action} {result.get('outcome')}")
        return result["payload"]

    def setup(self,profile):
        for name,digest in profile["modules"].items():
            if hashlib.sha256((BRIDGE/"modules"/name).read_bytes()).hexdigest()!=digest:
                raise RuntimeError("module changed")
            module_ids={"GdiaOpenTab.dll":"transfer-tab-reader","GdiaPlayerDeposit.dll":"player-deposit","GdiaEquip1.dll":"equipped-gear-v1","GdiaSkillReader1.dll":"skill-reader-v1","GdiaBagRouter2.dll":"inventory-actions-v2","GdiaStashRouting2.dll":"inventory-actions-v2"}
            try:
                self.invoke("agent.unload_module",{"moduleId":module_ids[name]})
            except RuntimeError as e:
                if str(e)!="agent.unload_module rejected":
                    raise
            self.invoke("agent.load_module",{"file":name,"sha256":digest})


def process(bridge,profile,deposit,sort):
    items=lambda: bridge.invoke("inventory.snapshot")["items"]
    checked=False
    def before_move():
        nonlocal checked
        if not checked:
            backup()
            checked=True
    print("stash-open rules active",flush=True)
    carried=items()
    if deposit and any("/materia/" in i["record"] or "/crafting/materials/" in i["record"] or i["record"].endswith("/scrapmetal.dbr") for i in carried):
        before_move()
        bridge.invoke("player.deposit_reagents")
        after=items()
        print("reagent deposit",sum(i["stack"] for i in carried)-sum(i["stack"] for i in after),flush=True)
        carried=after
    if not sort:
        return
    tags={s["tag"] for s in bridge.invoke("skills.snapshot")["skills"] if s["level"]}
    if not set(profile["requiredMasteryTags"])<=tags:
        return
    worn={r[0] for r in bridge.invoke("equipment.records")}
    with sqlite3.connect(f"file:{IA}/data/userdata.db?mode=ro",uri=True) as db:
        for i in carried:
            target=route(db,i,worn,profile)
            if target is None:
                continue
            tab=bridge.invoke("transfer.current_tab")
            if not tab["open"] or tab["tab"]!=tab["total"]-1:
                break
            before_move()
            result=bridge.invoke("item.quick_drop",{"target":target,"itemId":i["itemId"],"fingerprint":i["fingerprint"]})
            if target=="ia_deposit" and any(j["itemId"]==i["itemId"] for j in items()):
                raise RuntimeError("transfer not verified")
            print(target,i["record"],result,flush=True)


def main():
    bridge=None
    previous=None
    loaded=None
    while True:
        try:
            if bridge is None:
                bridge=Bridge()
            if not bridge.refresh():
                previous=None
                time.sleep(3)
                continue
            key=(bridge.session,bridge.context["generation"],bridge.context["characterId"])
            profile=json.loads((LOCAL/"stash-profile.json").read_text())
            if loaded!=key:
                bridge.setup(profile)
                loaded=key
            tab=bridge.invoke("transfer.current_tab")
            opened=bool(tab["open"])
            intake=opened and tab["total"]>0 and tab["tab"]+1==tab["total"]
            state=(key,opened,intake)
            if state!=previous:
                prior=previous if previous and previous[0]==key else (key,False,False)
                previous=state
                if opened and (not prior[1] or intake and not prior[2]):
                    process(bridge,profile,not prior[1],intake and not prior[2])
            time.sleep(1)
        except Exception as e:
            print("stash watcher:",str(e),flush=True)
            bridge=None
            time.sleep(3)


if __name__=="__main__":
    main()
