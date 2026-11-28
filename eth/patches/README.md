# Patches

Two patches against the west workspace (`~/zephyrproject`). With them, the
PYNQ-Z2 runs Zephyr with the Zynq-7000 PL310 L2 cache on, and the GEM Ethernet
DMA still works. Neither is upstream. They are independent of each other and
can be applied in either order.

| File | Repo | Apply on |
|---|---|---|
| `zephyr-pynqz2-l2-cache.patch` | `~/zephyrproject/zephyr` | `main` |
| `hal_cmsis-l2c-way-ops.patch` | `~/zephyrproject/modules/hal/cmsis` | `manifest-rev` |

Both are `git format-patch` mboxes: `git am` recreates the original commits
with their author and messages. For a file-by-file explanation, see
`boards/tul/pynqz2/support/CACHE_INFO.md` and `WALKTHROUGH.md`.

## Applying

```bash
P=~/ZephyrWorkspace/Scratch/patches

# Zephyr: new branch from main
cd ~/zephyrproject/zephyr
git switch -c pynqz2-l2 main
git am $P/zephyr-pynqz2-l2-cache.patch

# hal_cmsis: new branch from the revision west checked out
cd ~/zephyrproject/modules/hal/cmsis
git switch -c pynqz2-l2 manifest-rev
git am $P/hal_cmsis-l2c-way-ops.patch
```

- Dry run: `git apply --check <patch>`.
- If `git am` stops on a conflict, fix the files, then
  `git add <files> && git am --continue`. To give up, run `git am --abort`.
- `west update` leaves `zephyr` alone, because it's the manifest repo. It does
  check out `manifest-rev` again in `modules/hal/cmsis`. Afterwards, run
  `git switch pynqz2-l2` there, or apply the patch again.
- Do a pristine build after applying or removing the patches:
  `west build -b pynqz2 scrap -DBOARD_ROOT=$(pwd) -p always`.

## Regenerating

```bash
P=~/ZephyrWorkspace/Scratch/patches
git -C ~/zephyrproject/zephyr format-patch --stdout main..pynqz2 \
    > $P/zephyr-pynqz2-l2-cache.patch
git -C ~/zephyrproject/modules/hal/cmsis format-patch --stdout manifest-rev..pynqz2 \
    > $P/hal_cmsis-l2c-way-ops.patch
```

## Removing

```bash
git -C ~/zephyrproject/zephyr switch main
git -C ~/zephyrproject/modules/hal/cmsis checkout manifest-rev
```
