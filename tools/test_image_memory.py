#!/usr/bin/env python3
"""Exercise the actual viewer eviction functions under a simulated 8 MB heap."""
from pathlib import Path
import re
import subprocess
import tempfile

root = Path(__file__).resolve().parent.parent
source = (root / 'components/app_imgview/app_imgview.c').read_text()


def function(name):
    start = re.search(r'^static [^\n]*\b' + name + r'\([^\n]*\)\s*\{', source, re.M).start()
    begin = source.index('{', start)
    depth = 1
    end = begin + 1
    while depth:
        depth += (source[end] == '{') - (source[end] == '}')
        end += 1
    return source[start:end]


start = source.index('struct pc_s {')
entry = source[start:source.index('};', start) + 2]
macros = '\n'.join(re.search(r'^#define ' + name + r'\b[^\n]*', source, re.M).group()
                   for name in ('PC_N', 'PC_MAX_OV', 'PC_MAX_WIN', 'FG_RESERVE'))
program = r'''
#include <stdlib.h>
#include <stdint.h>
#include <stdbool.h>
#include <string.h>
#include <assert.h>
#include <stdio.h>
static const size_t total = 8 * 1024 * 1024, metadata = 3 * 1024 * 1024;
static size_t used = 3 * 1024 * 1024;
static void *allocate(size_t n) {
    assert(used + n <= total);
    size_t *p = malloc(n + sizeof *p); assert(p); *p = n; used += n; return p + 1;
}
static void release(void *p) { if (p) { size_t *h = (size_t *)p - 1; used -= *h; free(h); } }
static size_t heap_caps_get_largest_free_block(int caps) { (void)caps; return total - used; }
typedef int jf_t;
static void jf_close(jf_t *p) { (void)p; }
#define MALLOC_CAP_SPIRAM 1
#define xSemaphoreTakeRecursive(a, b) ((void)0)
#define xSemaphoreGiveRecursive(a) ((void)0)
#define ESP_LOGI(...) ((void)0)
#define free release
typedef struct pc_s pc_t;
''' + entry + '\n' + macros + r'''
static pc_t pcs[PC_N], *cur;
static int pre_n, pre_gen;
''' + '\n'.join(function(name) for name in ('pc_drop', 'pc_win_bytes', 'pc_trim_win',
                                           'pc_bytes', 'pc_trim', 'psram_block', 'make_room')) + r'''
int main(void) {
    for (int turn = 0; turn < 1000; turn++) {
        int current = turn % PC_N, busy = (current + 1) % PC_N;
        for (int i = 0; i < PC_N; i++) {
            pc_t *p = &pcs[i];
            p->state = 2; p->used = i;
            p->ovw = 512; p->ovh = i == current ? 400 : 150;
            p->winw = 512; p->winh = i == current ? 600 : 200;
            p->ov = allocate((size_t)p->ovw * p->ovh * 2);
            p->win = allocate((size_t)p->winw * p->winh * 2);
        }
        cur = &pcs[current]; pcs[busy].making = 1;
        void *active = cur->ov, *work = pcs[busy].ov;
        pc_trim_win(); pc_trim();
        assert(cur->ov == active && pcs[busy].ov == work);
        assert(make_room(3500 * 1024));
        assert(!make_room(5 * 1024 * 1024)); // protected current/work buffers stay intact
        assert(cur->ov == active && pcs[busy].ov == work);
        cur = NULL;
        for (int i = 0; i < PC_N; i++) pc_drop(&pcs[i]);
        assert(used == metadata); // no accumulation across slideshow/browse transitions
    }
    puts("Viewer eviction: 1000 transitions, current/work protected, no retained allocation growth.");
}
'''
with tempfile.TemporaryDirectory() as folder:
    test = Path(folder) / 'memory.c'
    test.write_text(program)
    binary = Path(folder) / 'memory'
    subprocess.run(['cc', '-O1', '-g', '-fsanitize=address,undefined', str(test), '-o', str(binary)], check=True)
    subprocess.run([str(binary)], check=True)
