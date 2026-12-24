/* The engine's copy of the public domain stb image reader and writer. */
#define STB_IMAGE_IMPLEMENTATION
#define STBI_ONLY_PNG
#define STBI_ONLY_JPEG
#include "stb_image.h"
#define STB_IMAGE_WRITE_IMPLEMENTATION
#include "stb_image_write.h"
#include "Stb.h"

namespace mk {

unsigned char* pictureLoad(const char* path, int& w, int& h) { int n; return stbi_load(path, &w, &h, &n, 4); }
void pictureFree(unsigned char* p) { stbi_image_free(p); }
bool pictureSize(const unsigned char* d, int size, int& w, int& h) { int n; return stbi_info_from_memory(d, size, &w, &h, &n) != 0; }
bool pictureWritePng(const char* path, int w, int h, const unsigned char* rgba) { return stbi_write_png(path, w, h, 4, rgba, w * 4) != 0; }

}  // namespace mk
