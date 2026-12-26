#!/usr/bin/env python3
"""Mise à jour de Silky par Bluetooth, depuis le PC (BlueZ + bleak).

  ota_ble.py associer [--code-fichier F]   Une seule fois : association (accepter sur Silky,
                                           puis taper le code qu'il affiche, ou l'écrire dans F)
  ota_ble.py firmware.bin                  Envoie le firmware ; Silky vérifie le MD5 et redémarre

Même protocole que l'app Compagnon (voir l'en-tête de src/Bluetooth.cpp).
Dépendance : pip install bleak
"""
import argparse
import asyncio
import hashlib
import json
import os
import sys
import time

from bleak import BleakClient, BleakScanner

SERVICE = "c376a333-7d4f-4a0b-b71c-5c2c3be779ad"
RX = "daa9c59c-9171-49a3-b25b-0aee044b351c"
TX = "fb68d424-9b93-434e-9331-c0d9072fe72f"
OTA = "5b1f0a7e-3c2d-4e8b-9a61-7d0c2b4f8e13"
FENETRE = 32 * 1024                 # Jamais plus d'avance que ça sur Silky (tampon de 64 Ko)


async def trouver(adresse):
    if adresse:
        return adresse
    print("Recherche de Silky…")
    d = await BleakScanner.find_device_by_filter(
        lambda d, a: SERVICE in [u.lower() for u in a.service_uuids], timeout=15)
    if not d:
        sys.exit("Silky introuvable (allumé, Bluetooth actif ?)")
    return d.address


# ---------------------------------------------------------------- Association
async def associer(adresse, code_fichier):
    from dbus_fast import BusType
    from dbus_fast.aio import MessageBus
    from dbus_fast.service import ServiceInterface, method

    def lire_code():
        if not code_fichier:
            return int(input("Code affiché par Silky : "))
        print(f"En attente du code dans {code_fichier}…", flush=True)
        fin = time.time() + 85
        while time.time() < fin:
            if os.path.exists(code_fichier):
                c = open(code_fichier).read().strip()
                os.remove(code_fichier)
                if c:
                    return int(c)
            time.sleep(0.3)
        raise RuntimeError("pas de code")

    class Agent(ServiceInterface):
        def __init__(self):
            super().__init__("org.bluez.Agent1")

        @method()
        def Release(self): pass

        @method()
        def RequestPasskey(self, device: "o") -> "u":
            return lire_code()

        @method()
        def RequestPinCode(self, device: "o") -> "s":
            return str(lire_code())

        @method()
        def DisplayPasskey(self, device: "o", passkey: "u", entered: "q"): pass

        @method()
        def RequestConfirmation(self, device: "o", passkey: "u"): pass

        @method()
        def RequestAuthorization(self, device: "o"): pass

        @method()
        def AuthorizeService(self, device: "o", uuid: "s"): pass

        @method()
        def Cancel(self): pass

    bus = await MessageBus(bus_type=BusType.SYSTEM).connect()
    bus.export("/silkyos/agent", Agent())
    intro = await bus.introspect("org.bluez", "/org/bluez")
    gestion = bus.get_proxy_object("org.bluez", "/org/bluez", intro).get_interface("org.bluez.AgentManager1")
    await gestion.call_register_agent("/silkyos/agent", "KeyboardOnly")
    await gestion.call_request_default_agent("/silkyos/agent")

    adresse = await trouver(adresse)
    print(f"Connexion à {adresse} : accepte sur Silky, puis donne le code qu'il affiche", flush=True)
    # Association lancée par le PC (Device1.Pair) : à faire avec Silky en mode association
    # (Réglages > Bluetooth > Associer), sinon il demande d'abord s'il accepte
    chemin = "/org/bluez/hci0/dev_" + adresse.upper().replace(":", "_")
    intro = await bus.introspect("org.bluez", chemin)
    appareil = bus.get_proxy_object("org.bluez", chemin, intro).get_interface("org.bluez.Device1")
    # L'agent reste enregistré pendant tous les essais : Silky peut aussi lancer l'association
    fin = time.time() + 240
    while True:
        try:
            await appareil.call_pair()
            break
        except Exception as e:
            if "AlreadyExists" in str(e):
                break
            print(f"Essai raté ({e}), on recommence", flush=True)
            if time.time() > fin:
                sys.exit("Association échouée")
            await asyncio.sleep(3)
    await appareil.set_trusted(True)
    print("Associé", flush=True)
    await gestion.call_unregister_agent("/silkyos/agent")


# ---------------------------------------------------------------- Mise à jour
async def envoyer(adresse, chemin):
    octets = open(chemin, "rb").read()
    if len(octets) < 100_000 or octets[0] != 0xE9:
        sys.exit("Ce n'est pas un firmware SilkyOS")
    md5 = hashlib.md5(octets).hexdigest()
    adresse = await trouver(adresse)

    file = asyncio.Queue()
    tampon = bytearray()

    def notif(_, data):
        tampon.extend(data)
        while b"\n" in tampon:
            i = tampon.index(b"\n")
            ligne = bytes(tampon[:i]).strip()
            del tampon[:i + 1]
            try:
                o = json.loads(ligne)
            except ValueError:
                continue
            if o.get("t") == "ota":
                file.put_nowait(o)

    async def attendre(ms):
        try:
            o = await asyncio.wait_for(file.get(), ms / 1000)
        except asyncio.TimeoutError:
            sys.exit("Silky ne répond plus")
        if "err" in o:
            sys.exit("Silky : " + o["err"])
        return o

    async with BleakClient(adresse, timeout=30) as c:
        await c.start_notify(TX, notif)
        morceau = max(20, c.mtu_size - 3)
        await c.write_gatt_char(RX, (json.dumps({"t": "ota", "taille": len(octets), "md5": md5}) + "\n").encode(), response=True)
        await attendre(10_000)                       # "pret"

        debut = time.time()
        envoye = acquitte = 0
        while envoye < len(octets):
            while not file.empty():
                acquitte = (await attendre(0)).get("recu", acquitte)
            while envoye - acquitte >= FENETRE:
                acquitte = (await attendre(15_000)).get("recu", acquitte)
            n = min(morceau, len(octets) - envoye)
            await c.write_gatt_char(OTA, octets[envoye:envoye + n], response=False)
            envoye += n
            p = acquitte * 100 // len(octets)
            print(f"\r{p:3d} %  {acquitte / 1024 / max(time.time() - debut, 0.1):.0f} Ko/s", end="", flush=True)
        while True:
            o = await attendre(30_000)
            if "fin" in o:
                break
        print(f"\rInstallé en {time.time() - debut:.0f} s : Silky redémarre")


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("action", help="'associer' ou le chemin du firmware.bin")
    ap.add_argument("--adresse", default=os.environ.get("SILKY_ADRESSE"), help="Adresse Bluetooth de Silky")
    ap.add_argument("--code-fichier", help="Lire le code d'association dans ce fichier (non interactif)")
    a = ap.parse_args()
    if a.action == "associer":
        asyncio.run(associer(a.adresse, a.code_fichier))
    else:
        asyncio.run(envoyer(a.adresse, a.action))


if __name__ == "__main__":
    main()
