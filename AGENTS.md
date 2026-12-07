# Test isolation

Run automated game, graphics, and OpenXR tests through `scripts/run-isolated-test.sh`. Use its private Xvfb option when a display is needed. If isolation or the software renderer fails, stop that test. Keep GPU devices, host display sockets, and hardware graphics runtimes out of automated tests. Never fall back to the desktop, Gamescope on the host GPU, or a hardware ICD. The CTest suite uses CPU code and mocked graphics calls.
