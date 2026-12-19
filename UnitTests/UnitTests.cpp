
#include <cstdio>
#include <new>

#include "Queue.h"

int RunHashMapTests();
int RunBitSetTests();
int RunGroupTests();
int RunSendTermsTests();
int RunGetBestTermsTests();
int RunDeleteTests();
int RunRegistryTests();
int RunProtocolTests();
int RunSocketTests();
int RunSchedulerTests();
int RunWorkerPoolTests();
int RunOperationCodecTests();
int RunOperationProcessorTests();
int RunSenderTests();
int RunConnectionTableTests();
int RunSessionRegistryTests();

static int failed = 0;

static void Check(bool condition, const char* testName)
{
    if (condition)
    {
        std::printf("[PASS] %s\n", testName);
    }
    else
    {
        std::printf("[FAIL] %s\n", testName);
        ++failed;
    }
}

int main()
{
    Queue queue;
    void* result = nullptr;

    Check(queue.IsEmpty(), "Prazan red");
    Check(queue.Size() == 0, "Pocetna velicina");
    Check(!queue.Dequeue(result), "Dequeue praznog reda");
    Check(!queue.Peek(result), "Peek praznog reda");

    int a = 10;
    int b = 20;
    int c = 30;

    Check(queue.Enqueue(&a), "Dodavanje prvog");
    Check(queue.Enqueue(&b), "Dodavanje drugog");
    Check(queue.Enqueue(&c), "Dodavanje treceg");

    Check(queue.Size() == 3,
        "Velicina nakon dodavanja");

    Check(
        queue.Peek(result) &&
        *static_cast<int*>(result) == 10,
        "Peek vraca prvi element");

    Check(queue.Size() == 3,
        "Peek ne uklanja element");

    Check(
        queue.Dequeue(result) &&
        *static_cast<int*>(result) == 10,
        "FIFO prvi element");

    Check(
        queue.Dequeue(result) &&
        *static_cast<int*>(result) == 20,
        "FIFO drugi element");

    Check(
        queue.Dequeue(result) &&
        *static_cast<int*>(result) == 30,
        "FIFO treci element");

    Check(queue.IsEmpty(),
        "Red je ponovo prazan");

    Check(queue.Enqueue(&a), "Ponovno dodavanje");

    Check(queue.Size() == 1,
        "Velicina ponovnog reda");

    queue.Clear();

    Check(queue.IsEmpty(), "Clear prazni red");

    Check(queue.Size() == 0,
        "Clear resetuje velicinu");

    Check(!queue.Enqueue(nullptr),
        "Odbijanje nullptr");

    int* values = new (std::nothrow) int[10000];

    if (values == nullptr)
    {
        Check(false, "Alokacija 10000 elemenata");
    }
    else
    {
        bool added = true;

        for (int i = 0; i < 10000; ++i)
        {
            values[i] = i;

            if (!queue.Enqueue(&values[i]))
                added = false;
        }

        Check(added, "Dodavanje 10000 elemenata");

        Check(queue.Size() == 10000,
            "Velicina 10000");

        bool correctOrder = true;

        for (int i = 0; i < 10000; ++i)
        {
            if (!queue.Dequeue(result) ||
                result != &values[i])
            {
                correctOrder = false;
                break;
            }
        }

        Check(correctOrder,
            "FIFO redosled 10000 elemenata");

        queue.Clear();

        Check(queue.IsEmpty(),
            "Zavrsno oslobadjanje reda");

        delete[] values;
    }

    failed += RunHashMapTests();
    failed += RunBitSetTests();
    failed += RunGroupTests();
    failed += RunSendTermsTests();
    failed += RunGetBestTermsTests();
    failed += RunDeleteTests();
    failed += RunRegistryTests();
    failed += RunProtocolTests();
    failed += RunSocketTests();
    failed += RunSchedulerTests();
    failed += RunWorkerPoolTests();
    failed += RunOperationCodecTests();
    failed += RunOperationProcessorTests();
    failed += RunSenderTests();
    failed += RunConnectionTableTests();
    failed += RunSessionRegistryTests();

    std::printf(
        "\nNeuspesnih testova: %d\n",
        failed);

    return failed == 0 ? 0 : 1;
}
