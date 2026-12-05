from pathlib import Path
import shutil
import subprocess
import tempfile
import unittest


NATIVE = Path(__file__).resolve().parents[1] / "native"


class NativeInputTests(unittest.TestCase):
    def test_pagepress_press_release_state_machine(self):
        compiler = shutil.which("cc")
        if not compiler:
            self.skipTest("C compiler unavailable")

        # Compile the same state machine used by the Linux evdev adapter, so
        # key behavior can be tested on macOS as well as Linux.
        source = r'''
            #include <assert.h>
            #include "fsr_input_retry.h"
            #include "fsr_key_state.h"

            int main(void)
            {
                FsrKeyState state;
                unsigned blocked;

                fsr_keys_reset(&state, 0, 0);
                assert(fsr_keys_handle(&state, 104, 1) == -1);
                assert(fsr_keys_handle(&state, 104, 1) == 0);
                assert(fsr_keys_handle(&state, 104, 2) == 0);
                assert(fsr_keys_handle(&state, 109, 1) == 1);
                assert(fsr_keys_handle(&state, 109, 2) == 0);
                assert(fsr_keys_handle(&state, 104, 0) == 0);
                assert(fsr_keys_handle(&state, 104, 1) == -1);
                assert(fsr_keys_handle(&state, 109, 1) == 0);
                assert(fsr_keys_handle(&state, 104, 0) == 0);
                assert(fsr_keys_handle(&state, 109, 0) == 0);
                assert(fsr_keys_handle(&state, 109, 1) == 1);

                /* A press held when the reader gains focus must not turn. */
                fsr_keys_reset(&state, 1, 1);
                assert(fsr_keys_handle(&state, 104, 1) == 0);
                assert(fsr_keys_handle(&state, 109, 2) == 0);
                assert(fsr_keys_handle(&state, 104, 0) == 0);
                assert(fsr_keys_handle(&state, 104, 1) == -1);

                /* Dropped kernel records cannot be trusted until resync. */
                state.desynchronized = 1;
                assert(fsr_keys_handle(&state, 104, 0) == 0);
                assert(fsr_keys_handle(&state, 109, 1) == 0);
                fsr_keys_reset(&state, 0, 1);
                assert(fsr_keys_handle(&state, 104, 1) == -1);
                assert(fsr_keys_handle(&state, 109, 1) == 0);
                assert(fsr_keys_handle(&state, 109, 0) == 0);
                assert(fsr_keys_handle(&state, 109, 1) == 1);

                fsr_keys_reset(&state, 0, 0);
                assert(fsr_keys_handle(&state, 116, 1) == 0);
                assert(fsr_keys_handle(&state, 0, 1) == 0);
                assert(fsr_keys_handle(&state, 109, -1) == 0);
                assert(fsr_keys_handle(&state, 109, 4) == 0);
                assert(fsr_keys_handle(&state, 109, 2) == 0);
                assert(fsr_keys_handle(&state, 109, 1) == 0);
                assert(fsr_keys_handle(&state, 109, 0) == 0);
                assert(fsr_keys_handle(&state, 109, 1) == 1);

                /* Preserve a held key across direct-to-system handoff. */
                blocked = fsr_keys_held_mask(&state);
                assert(fsr_keys_block_system(&blocked, 1, 1, 0));
                assert(fsr_keys_block_system(&blocked, 1, 1, 0));
                assert(!fsr_keys_block_system(&blocked, -1, 1, 0));
                assert(fsr_keys_block_system(&blocked, 1, 0, 0));
                assert(!fsr_keys_block_system(&blocked, 1, 1, 0));
                assert(fsr_keys_block_system(&blocked, -1, 1, 1));
                assert(fsr_keys_block_system(&blocked, -1, 0, 1));
                assert(!fsr_keys_block_system(&blocked, -1, 1, 0));

                /* Retry a transient grab failure in the same eligible view,
                 * but avoid repeated discovery on each web polling callback. */
                FsrInputRetry retry = {0, 0};
                assert(fsr_retry_due(&retry, 100));
                assert(!fsr_retry_due(&retry, 100));
                assert(!fsr_retry_due(&retry, 104));
                assert(fsr_retry_due(&retry, 105));
                assert(!fsr_retry_due(&retry, 106));
                assert(fsr_retry_due(&retry, 80)); /* adjusted wall clock */
                retry.attempted = 0; /* loss of focus, wake, or menu */
                assert(fsr_retry_due(&retry, 80));
                assert(!fsr_retry_due(&retry, (time_t)-1));
                return 0;
            }
        '''
        with tempfile.TemporaryDirectory() as directory:
            source_path = Path(directory) / "test.c"
            executable = Path(directory) / "test-fsr-keys"
            source_path.write_text(source)
            subprocess.run(
                [compiler, "-std=c99", "-Wall", "-Wextra", "-Werror", "-I", str(NATIVE),
                 str(source_path), "-o", str(executable)],
                check=True,
            )
            subprocess.run([str(executable)], check=True)


if __name__ == "__main__":
    unittest.main()
