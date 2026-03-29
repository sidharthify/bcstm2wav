# bcstm2wav

A command-line tool that batch-converts Nintendo 3DS `.bcstm` audio files to PCM `.wav` using [vgmstream-cli](https://github.com/vgmstream/vgmstream).

Written in C, targeting Linux. Inspired by [HouseBreaker's original C# tool](https://github.com/HouseBreaker/BCSTM-to-WAV-Converter).

## Dependencies

- **gcc** (or any C11-compatible compiler)
- **vgmstream-cli** — for the actual audio decoding

```bash
# Ubuntu/Debian
sudo apt install vgmstream-tools

# Or build from source: https://github.com/vgmstream/vgmstream
```

## Build

```bash
make
```

This produces the `./bcstm-to-wav` binary. Optionally install system-wide:

```bash
sudo make install
```

## Usage

```
bcstm2wav <file|dir> [<file|dir> ...] [-o <output_dir>]
```

| Argument | Description |
|---|---|
| `<file>` | Convert a single `.bcstm` file |
| `<dir>` | Convert all `.bcstm` files in a directory (parallel) |
| `-o <output_dir>` | Write `.wav` files here (default: `<input_dir>/converted/`) |

### Examples

```bash
# Convert a single file → ./converted/song.wav
./bcstm2wav song.bcstm

# Convert all .bcstm files in a folder
./bcstm2wav /path/to/bcstm/

# Convert with custom output directory
./bcstm2wav /path/to/bcstm/ -o /tmp/wav_output/

# Multiple inputs
./bcstm2wav file1.bcstm file2.bcstm /path/to/dir/ -o /tmp/out/
```

## vgmstream-cli lookup order

1. `VGMStream/vgmstream-cli` next to the executable (drop-in replacement for the original Windows layout)
2. `vgmstream-cli` on your `$PATH`

## License

MIT
