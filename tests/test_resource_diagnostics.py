from pathlib import Path
import shutil
import subprocess
import tempfile
import unittest


NATIVE = Path(__file__).resolve().parents[1] / "native"


class ResourceDiagnosticsTests(unittest.TestCase):
    def test_bounded_private_resource_summaries(self):
        compiler = shutil.which("cc")
        if not compiler:
            self.skipTest("a C compiler is required")

        source = r'''
            #include <assert.h>
            #include "resource_diagnostics.h"

            int main(void)
            {
                ResourceDiagnostics diagnostics = {0};
                char summary[256];

                resource_diagnostics_begin(&diagnostics, false, 0);
                resource_diagnostics_block(&diagnostics, "http://private.example/book", false);
                resource_diagnostics_status(&diagnostics, 404);
                assert(!resource_diagnostics_summary(&diagnostics, 0, true,
                                                     summary, sizeof(summary)));

                resource_diagnostics_begin(&diagnostics, true, 0);
                resource_diagnostics_status(&diagnostics, 200);
                resource_diagnostics_status(&diagnostics, 304);
                assert(!resource_diagnostics_summary(&diagnostics, 0, true,
                                                     summary, sizeof(summary)));

                resource_diagnostics_block(&diagnostics, "HTTP://private.example/book", false);
                resource_diagnostics_block(&diagnostics, "file:///private/file", false);
                resource_diagnostics_block(&diagnostics, "http://private.example/book", true);
                resource_diagnostics_status(&diagnostics, 1);
                resource_diagnostics_status(&diagnostics, 6);
                resource_diagnostics_status(&diagnostics, 11);
                resource_diagnostics_status(&diagnostics, 4);
                resource_diagnostics_status(&diagnostics, 404);
                resource_diagnostics_status(&diagnostics, 503);
                assert(!resource_diagnostics_summary(&diagnostics, RESOURCE_DIAG_INTERVAL_US - 1,
                                                     false, summary, sizeof(summary)));
                assert(resource_diagnostics_summary(&diagnostics, RESOURCE_DIAG_INTERVAL_US,
                                                    false, summary, sizeof(summary)));
                assert(!strcmp(summary, "resources cycle=1 block_http=1 block_other=1 "
                                        "block_redirect=1 cancel=1 tls=2 transport=1 http4xx=1 http5xx=1"));
                assert(!strstr(summary, "private"));
                assert(!resource_diagnostics_summary(&diagnostics, RESOURCE_DIAG_INTERVAL_US,
                                                     true, summary, sizeof(summary)));

                /* A new main-document cycle clears counters, preserving the cap. */
                resource_diagnostics_begin(&diagnostics, true, RESOURCE_DIAG_INTERVAL_US);
                resource_diagnostics_status(&diagnostics, 400);
                assert(!resource_diagnostics_summary(&diagnostics, RESOURCE_DIAG_INTERVAL_US,
                                                     false, summary, sizeof(summary)));
                assert(resource_diagnostics_summary(&diagnostics, RESOURCE_DIAG_INTERVAL_US,
                                                    true, summary, sizeof(summary)));
                assert(strstr(summary, "cycle=2"));
                assert(strstr(summary, "http4xx=1"));

                /* Saturation and a short output buffer cannot discard pending counters. */
                for (unsigned i = 0; i < RESOURCE_DIAG_MAX_COUNT + 20; ++i)
                    resource_diagnostics_status(&diagnostics, 500);
                assert(!resource_diagnostics_summary(&diagnostics, 0, true, summary, 8));
                assert(resource_diagnostics_summary(&diagnostics, 0, true, summary, sizeof(summary)));
                assert(strstr(summary, "http5xx=9999"));

                while (diagnostics.reports < RESOURCE_DIAG_MAX_REPORTS) {
                    resource_diagnostics_begin(&diagnostics, true, 0);
                    resource_diagnostics_status(&diagnostics, 502);
                    assert(resource_diagnostics_summary(&diagnostics, 0, true, summary, sizeof(summary)));
                }
                resource_diagnostics_begin(&diagnostics, true, 0);
                resource_diagnostics_status(&diagnostics, 404);
                assert(!diagnostics.enabled);
                assert(!resource_diagnostics_summary(&diagnostics, 0, true, summary, sizeof(summary)));
                return 0;
            }
        '''
        with tempfile.TemporaryDirectory() as directory:
            source_path = Path(directory) / "test.c"
            executable = Path(directory) / "test-resource-diagnostics"
            source_path.write_text(source)
            subprocess.run(
                [compiler, "-std=c99", "-Wall", "-Wextra", "-Werror", "-I", str(NATIVE),
                 str(source_path), "-o", str(executable)],
                check=True,
            )
            subprocess.run([str(executable)], check=True)


if __name__ == "__main__":
    unittest.main()
