# Spot It Generator

Generates Spot It (Dobble) cards from your own images and prepares them for printing.

## Usage

### 1. Create the folders

In the directory where you'll work, create three folders:

- `png_images/`
- `icons/`
- `cards/`

### 2. Save the images

Save all your images inside `png_images/` using this naming format:

```
i<index>_<name>.png
```

For example:

```
png_images/i0_dog.png
png_images/i1_water.png
png_images/i2_duck.png
```

> **The most important part is the index.** The number after the `i` defines each image's position in the card set. If you change an index, you change which symbols appear together. The `<name>` is just a label for you and can be any text without spaces.

### 3. Convert the images

Run the `png2pam.sh` script to convert the images into a format the C program can read more easily:

```bash
./png2pam.sh
```

The converted images are saved in `icons/`.

### 4. Generate the cards

Download the executable from the **Releases** tab of the repository and run it from the directory where the `icons/` and `cards/` folders are located:

```bash
./spot_it
```

The cards are saved in `cards/`.

### 5. Prepare the sheets for printing

Run the same command with the `--full` option:

```bash
./spot_it --full
```

This gathers the cards onto white sheets ready to print.

## For developers

You need CMake and a C compiler.

```bash
cmake -S . -B build
cmake --build build
```

The executable is placed in `build/`. To generate the cards from the build:

```bash
./build/spot_it
./build/spot_it --full
```

To clean the build directory:

```bash
rm -rf build
```
