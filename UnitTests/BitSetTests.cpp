
#include <cstdio>
#include "BitSet.h"

static int bitSetFailed = 0;

static void CheckBitSet(bool condition, const char* name)
{
    if (condition)
        printf("[PASS] %s\n", name);
    else
    {
        printf("[FAIL] %s\n", name);
        bitSetFailed++;
    }
}

int RunBitSetTests()
{
    bitSetFailed = 0;

    printf("\n--- BITSET TESTOVI ---\n");

    BitSet bits(1000);

    // Test 1: Pocetno stanje
    CheckBitSet(bits.IsValid(), "Validan BitSet");
    CheckBitSet(bits.IsEmpty(), "Pocetno prazan");
    CheckBitSet(bits.Count() == 0, "Pocetni broj termina");

    // Test 2: Dodavanje termina
    CheckBitSet(bits.Set(2), "Dodavanje termina 2");
    CheckBitSet(bits.Set(5), "Dodavanje termina 5");
    CheckBitSet(bits.Set(7), "Dodavanje termina 7");

    CheckBitSet(bits.Count() == 3, "Tri izabrana termina");

    // Test 3: Duplikati
    CheckBitSet(bits.Set(5), "Ponovno dodavanje termina 5");
    CheckBitSet(bits.Count() == 3, "Duplikat ne povecava broj");

    // Test 4: Provera termina
    CheckBitSet(bits.Contains(2), "Termin 2 postoji");
    CheckBitSet(bits.Contains(5), "Termin 5 postoji");
    CheckBitSet(!bits.Contains(9), "Termin 9 ne postoji");

    // Test 5: Brisanje
    CheckBitSet(bits.Remove(5), "Brisanje termina 5");
    CheckBitSet(!bits.Contains(5), "Termin 5 je uklonjen");
    CheckBitSet(bits.Count() == 2, "Broj nakon brisanja");

    // Test 6: Ponovno dodavanje
    CheckBitSet(bits.Set(5), "Ponovno dodavanje obrisanog");
    CheckBitSet(bits.Count() == 3, "Broj nakon ponovnog dodavanja");

    // Test 7: Nevalidni ID-jevi
    CheckBitSet(!bits.Set(1000), "Odbijanje ID 1000");
    CheckBitSet(!bits.Set(1001), "Odbijanje ID 1001");
    CheckBitSet(!bits.Remove(1000), "Nevalidno brisanje");
    CheckBitSet(!bits.Contains(1000), "Nevalidna provera");
    CheckBitSet(bits.Count() == 3, "Nevalidan ID ne menja stanje");

    // Test 8: Granice 64-bitnih blokova
    bits.Clear();

    CheckBitSet(bits.Set(0), "Prvi termin");
    CheckBitSet(bits.Set(63), "Granica prvog bloka");
    CheckBitSet(bits.Set(64), "Pocetak drugog bloka");
    CheckBitSet(bits.Set(999), "Poslednji termin");

    CheckBitSet(bits.Contains(0) &&
        bits.Contains(63) &&
        bits.Contains(64) &&
        bits.Contains(999),
        "Ispravan prelaz izmedju blokova");

    CheckBitSet(bits.Count() == 4, "Cetiri granicna termina");

    // Test 9: Svih 1000 termina
    bits.Clear();

    bool added = true;

    for (size_t i = 0; i < 1000; i++)
    {
        if (!bits.Set(i))
            added = false;
    }

    CheckBitSet(added, "Dodavanje svih 1000 termina");
    CheckBitSet(bits.Count() == 1000, "Broj 1000");

    bool allPresent = true;

    for (size_t i = 0; i < 1000; i++)
    {
        if (!bits.Contains(i))
        {
            allPresent = false;
            break;
        }
    }

    CheckBitSet(allPresent, "Svih 1000 termina postoji");

    // Test 10: Brisanje svih termina
    for (size_t i = 0; i < 1000; i++)
        bits.Remove(i);

    CheckBitSet(bits.IsEmpty(), "Svi termini obrisani");
    CheckBitSet(bits.Count() == 0, "Broj nakon brisanja");

    // Test 11: Clear
    bits.Set(10);
    bits.Set(20);
    bits.Clear();

    CheckBitSet(bits.IsEmpty(), "Clear prazni BitSet");
    CheckBitSet(!bits.Contains(10), "Clear uklanja termine");

    // Test 12: Nevalidna konfiguracija
    BitSet invalidZero(0);
    BitSet invalidLarge(1001);

    CheckBitSet(!invalidZero.IsValid(), "Odbijanje 0 termina");
    CheckBitSet(!invalidLarge.IsValid(), "Odbijanje 1001 termina");
    CheckBitSet(!invalidZero.Set(0), "Zabrana unosa u nevalidan BitSet");

    printf("Neuspesnih BitSet testova: %d\n",
        bitSetFailed);

    return bitSetFailed;
}
