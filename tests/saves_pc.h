/* The console's side of saves.c on the PC, for test.py. An "image" here is BLOCK bytes (1 for PS4 or 2 for PS5, whether it
   has a block, the block's 0x7000 bytes from 0x1000 on) and then a tar of its files. SPDX-License-Identifier: GPL-3.0-or-later */
static int opened;
static char opened_image[PATH];
#define run(...) (snprintf(command, sizeof(command), __VA_ARGS__), system(command))
static int image_left(void) { return opened; }
static int
image_close(void) {
  char command[4 * PATH];
  if(!access(FAKE "/nao-fecha", F_OK)) return -1;
  opened = 0;
  return run("head -c %d '%s' > '%s.h' && tar -cf - -C " POINT " . >> '%s.h' && cat '%s.h' > '%s' && rm '%s.h' && rm -rf " POINT "/*", BLOCK, opened_image, opened_image,
             opened_image, opened_image, opened_image, opened_image) ? -1 : 0;
}
static int
image_open(const char *image, const char *key) {
  char command[4 * PATH];
  int kind = 0, fd = open(image, O_RDONLY);
  if(read(fd, &kind, 1) != 1 || close(fd) || kind != (key ? 1 : 2) || (key && run("grep -q chave '%s'", key))) return -1;
  if(strncmp(image, SAVE_WORK "/", strlen(SAVE_WORK) + 1) || !access(FAKE "/nao-abre", F_OK)) return -1;   /* (not in its place) */
  snprintf(opened_image, sizeof(opened_image), "%s", image);
  opened = !run("tail -c +%d '%s' | tar -xf - -C " POINT, BLOCK + 1, image);
  return opened ? 0 : -1;
}
static int
block_call(const char *image, uint8_t *block, int put) {
  uint8_t kind[2] = {0};
  int fd = open(image, put ? O_RDWR : O_RDONLY), rc = 1;
  if(fd < 0 || pread(fd, kind, 2, 0) != 2) rc = -1;
  else if(!kind[1]) rc = 0;
  else if(put && !access(FAKE "/bloco-recusa", F_OK)) rc = -1;
  else if((put ? pwrite(fd, block, 0x7000, 0x1000) : pread(fd, block, 0x7000, 0x1000)) != 0x7000) rc = -1;
  if(fd >= 0) close(fd);
  return rc;
}
static int
usb_find(char out[32]) {
  snprintf(out, 32, FAKE "/usb");
  return access(out, F_OK);
}
static uint64_t room(const char *where) { return access(strstr(where, "/usb") ? FAKE "/usb-cheio" : FAKE "/cheio", F_OK) ? (uint64_t)64 << 30 : 1000; }
