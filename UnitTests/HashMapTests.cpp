
#include <cstdio>
#include <cstring>
#include "HashMap.h"

static int hashMapFailed = 0;

static void CheckHashMap(bool condition, const char* name)
{
    if (condition)
        printf("[PASS] %s\n", name);
    else
    {
        printf("[FAIL] %s\n", name);
        hashMapFailed++;
    }
}

int RunHashMapTests()
{
    hashMapFailed = 0;

    printf("\n--- HASH MAP TESTOVI ---\n");

    HashMap map;

    // Test 1: Prazna mapa
    CheckHashMap(map.IsValid(), "Inicijalizacija");
    CheckHashMap(map.IsEmpty(), "Prazna mapa");
    CheckHashMap(map.Size() == 0, "Pocetna velicina");
    CheckHashMap(map.Find("Grupa1") == nullptr,
        "Nepostojeci kljuc");

    // Test 2: Dodavanje elemenata
    int a = 10, b = 20, c = 30;

    CheckHashMap(map.Insert("Grupa1", &a),
        "Dodavanje prve grupe");
    CheckHashMap(map.Insert("Grupa2", &b),
        "Dodavanje druge grupe");
    CheckHashMap(map.Insert("Grupa3", &c),
        "Dodavanje trece grupe");

    CheckHashMap(map.Size() == 3,
        "Velicina nakon dodavanja");

    // Test 3: Pronalazenje
    CheckHashMap(map.Find("Grupa1") == &a,
        "Pronalazenje prve grupe");
    CheckHashMap(map.Find("Grupa2") == &b,
        "Pronalazenje druge grupe");
    CheckHashMap(map.Contains("Grupa3"),
        "Provera postojanja");
    CheckHashMap(!map.Contains("Grupa4"),
        "Nepostojeca grupa");

    // Test 4: Dupli kljuc
    CheckHashMap(!map.Insert("Grupa1", &c),
        "Odbijanje duplikata");
    CheckHashMap(map.Size() == 3,
        "Velicina nakon duplikata");
    CheckHashMap(map.Find("Grupa1") == &a,
        "Originalna vrednost ostaje");

    // Test 5: Brisanje
    CheckHashMap(map.Remove("Grupa2"),
        "Brisanje postojece grupe");
    CheckHashMap(!map.Contains("Grupa2"),
        "Obrisana grupa ne postoji");
    CheckHashMap(map.Size() == 2,
        "Velicina nakon brisanja");
    CheckHashMap(!map.Remove("Nepostojeca"),
        "Brisanje nepostojece grupe");

    // Test 6: Nevalidni ulazi
    CheckHashMap(!map.Insert(nullptr, &a),
        "Odbijanje null kljuca");
    CheckHashMap(!map.Insert("", &a),
        "Odbijanje praznog kljuca");
    CheckHashMap(!map.Insert("Nova", nullptr),
        "Odbijanje null vrednosti");

    char longKey[66];
    std::memset(longKey, 'x', 65);
    longKey[65] = '\0';

    CheckHashMap(!map.Insert(longKey, &a),
        "Odbijanje kljuca preko 64 bajta");

    // Test 7: Kolizije (svi kljucevi u jednom bucket-u)
    HashMap collisions(1);

    CheckHashMap(collisions.Insert("A", &a) &&
        collisions.Insert("B", &b) &&
        collisions.Insert("C", &c),
        "Dodavanje pri kolizijama");

    CheckHashMap(collisions.Find("A") == &a &&
        collisions.Find("B") == &b &&
        collisions.Find("C") == &c,
        "Pronalazenje pri kolizijama");

    CheckHashMap(collisions.Remove("B"),
        "Brisanje srednjeg cvora");

    CheckHashMap(collisions.Find("A") == &a &&
        collisions.Find("C") == &c,
        "Ostali elementi su sacuvani");

    CheckHashMap(collisions.Remove("C") &&
        collisions.Remove("A") &&
        collisions.IsEmpty(),
        "Brisanje svih kolizija");

    // Test 8: Veci broj elemenata
    HashMap largeMap;
    int values[1000];
    char key[32];

    bool added = true;

    for (int i = 0; i < 1000; i++)
    {
        values[i] = i;
        std::snprintf(key, sizeof(key), "Grupa_%d", i);

        if (!largeMap.Insert(key, &values[i]))
            added = false;
    }

    CheckHashMap(added, "Dodavanje 1000 grupa");
    CheckHashMap(largeMap.Size() == 1000,
        "Velicina 1000");

    bool found = true;

    for (int i = 0; i < 1000; i++)
    {
        std::snprintf(key, sizeof(key), "Grupa_%d", i);

        if (largeMap.Find(key) != &values[i])
        {
            found = false;
            break;
        }
    }

    CheckHashMap(found, "Pronalazenje 1000 grupa");

    // Test 9: Clear i ponovno koriscenje
    largeMap.Clear();

    CheckHashMap(largeMap.IsEmpty(),
        "Clear prazni hash mapu");
    CheckHashMap(largeMap.Size() == 0,
        "Clear resetuje velicinu");

    CheckHashMap(largeMap.Insert("NovaGrupa", &a),
        "Ponovno koriscenje mape");

    // Test 10: Nevalidan kapacitet
    HashMap invalidMap(0);

    CheckHashMap(!invalidMap.IsValid(),
        "Odbijanje nultog kapaciteta");
    CheckHashMap(!invalidMap.Insert("A", &a),
        "Bez unosa u nevalidnu mapu");

    printf("Neuspesnih HashMap testova: %d\n",
        hashMapFailed);

    return hashMapFailed;
}

