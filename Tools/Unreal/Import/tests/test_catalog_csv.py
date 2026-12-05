# American Vice - P15: valida Content/Data/AnimCatalog.csv sin abrir Unreal.
#   py -3 Tools/Unreal/Import/tests/test_catalog_csv.py
# Comprueba formato (cabecera exacta, enums, bools, prioridades, nombres unicos/ASCII) y cobertura minima:
# animaciones que piden otros paquetes (P06, P07, P10, P11, P12, P13) y las del sandbox.

import os
import sys
import unittest

_HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, os.path.dirname(_HERE))

import av_ue_common as C  # noqa: E402

CSV_PATH = os.path.normpath(os.path.join(_HERE, "..", "..", "..", "..", "Content", "Data", "AnimCatalog.csv"))

# Animaciones que referencian los contratos de otros paquetes (Docs/Architecture.md).
REQUIRED = {
    # P06 UAVImpactReactionDefinition.Stumble*
    "A_React_Stumble_Forward", "A_React_Stumble_Backward", "A_React_Stumble_Left", "A_React_Stumble_Right",
    # P07 GetUp montages
    "A_React_GetUp_FaceUp", "A_React_GetUp_FaceDown",
    # P11 capas aditivas
    "A_Loco_Additive_Breathing", "A_Loco_Additive_Fatigue", "A_Loco_Additive_Wounded",
    # P12 EAVTraversalType
    "A_Parkour_Vault_Low", "A_Parkour_Mantle_Low", "A_Parkour_Mantle_High", "A_Parkour_DropDown_Low",
    # Sandbox
    "A_Arrest_Surrender_HandsUp_Idle", "A_Arrest_Cuff_Standing_Officer", "A_Arrest_Cuff_Standing_Suspect",
    "A_Loot_Bag_Back_Overlay", "A_Loot_Cash_Stuff_Loop", "A_Loot_Safe_Open_Door",
    "A_Hideout_Place_Floor", "A_Hideout_Workbench_Loop", "A_Gang_Sign_1",
}
# P13 FAVVehicleEntryAnims por grupo de clase y lado.
for _g in ("Std", "Low", "High"):
    for _side in ("Left", "Right"):
        for _act in ("OpenDoor", "Enter", "Exit", "JackDriver", "BeingJacked", "JumpOut"):
            REQUIRED.add("A_Veh_%s_%s_%s" % (_g, _act, _side))

# P10 EAVLocomotionDatabaseKey: cada base debe tener al menos una animacion.
REQUIRED_DATABASES = {"Standing", "Crouching", "Sprinting", "Aiming", "Wounded", "InAir"}


class CatalogCsvTest(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.rows = C.read_catalog(CSV_PATH)
        cls.by_name = {r["Name"]: r for r in cls.rows}

    def test_header_and_format(self):
        self.assertEqual(C.validate_catalog(self.rows), [])

    def test_all_pending_initially(self):
        # Contrato: el CSV inicial tiene todo en Pending (los scripts lo avanzan despues).
        not_pending = [r["Name"] for r in self.rows if r["Status"] != "Pending" and not r["Asset"]]
        self.assertEqual(not_pending, [], "Filas con estado avanzado sin asset")

    def test_every_category_present(self):
        present = {r["Category"] for r in self.rows}
        self.assertEqual(set(C.CATEGORIES) - present, set())

    def test_required_animations(self):
        self.assertEqual(sorted(REQUIRED - set(self.by_name)), [])

    def test_pose_search_databases(self):
        dbs = {r["PoseSearchDatabase"] for r in self.rows if r["PoseSearchDatabase"]}
        self.assertEqual(REQUIRED_DATABASES - dbs, set())
        for r in self.rows:
            if r["PoseSearchDatabase"]:
                self.assertEqual(r["bRootMotion"], "True", "%s: Motion Matching requiere root motion" % r["Name"])

    def test_source_file_convention(self):
        for r in self.rows:
            if r["SourceFile"]:
                self.assertTrue(r["SourceFile"].endswith("/%s/%s.fbx" % (r["Category"], r["Name"])), r["Name"])

    def test_paired_animations_exist(self):
        # Notes "Par con X" debe apuntar a una fila existente.
        for r in self.rows:
            for token in r["Notes"].split(";"):
                token = token.strip()
                if token.startswith("Par con "):
                    self.assertIn(token[len("Par con "):].strip(), self.by_name, r["Name"])


if __name__ == "__main__":
    unittest.main(verbosity=1)
