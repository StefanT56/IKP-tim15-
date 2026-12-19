
# IKP — Тим 15

## Опис пројекта

Вишенитни TCP клијент-сервер систем за управљање групама
и гласање чланова за предложене термине.

Пројекат је реализован у C++-у уз Visual Studio 2022,
Windows API и Winsock2 библиотеку.

## Архитектура

- DataStructures — Queue, HashMap и BitSet.
- GroupCore — групе, чланови и консензус термина.
- NetworkCommon — комуникациони протокол и кодирање порука.
- ServerCore — Scheduler, WorkerPool, OperationProcessor,
  SessionRegistry, ConnectionTable и Sender.
- IKP_Projekat_15 — TCP серверска апликација.
- IKPClient — TCP клијентска апликација.
- UnitTests — јединични тестови.
- StressTests — први скуп стрес тестова.
- StressTests2 — други скуп стрес тестова.

## Обрада захтјева

1. TCP пријемник прихвата захтјев клијента.
2. Scheduler распоређује захтјев.
3. WorkerPool обезбјеђује радну нит.
4. OperationProcessor обрађује захтјев.
5. GroupCore извршава пословну операцију.
6. Sender припрема одговор који се шаље клијенту.

## Покретање

1. Отворити IKP_Projekat_15/IKP_Projekat_15.slnx
   у Visual Studio 2022.
2. Одабрати конфигурацију Debug и платформу x64.
3. Извршити Build Solution.
4. Покренути серверску апликацију.
5. Покренути IKPClient и повезати се са сервером.

## Тестирање

- UnitTests — тестирање структура података, пословних
  операција и серверских компоненти.
- StressTests и StressTests2 — тестови под оптерећењем.
- IKP_Projekat_15/IKP_TCP_Test.ps1 — TCP тестна скрипта.

## Перформансе

Директоријум docs/performance садржи:

- PerfMonitor_IKP15.ps1 — прикупљање метрика.
- PerfMetrics.csv — резултати мјерења.
- UMDH_Before.txt — подаци о меморији прије оптерећења.
- UMDH_AfterLoad_Probe.txt — подаци након оптерећења.

Праћене метрике обухватају процесор, меморију,
број нити и системске ресурсе.

## Аутори

Тим 15 — Инжењерство конкурентних програма.
