#ifndef IMAGE_VIEW_HPP
#define IMAGE_VIEW_HPP

#include <string>
#include <SDL3/SDL.h>

// The rendered image, read from a PNG file into a texture.
class ImageView {
  private:
    SDL_Renderer* renderer;

  public:
    SDL_Texture* texture;  // NULL when no image is loaded

    int width;             // size of the image file in pixels
    int height;

    std::string path;      // file the texture was loaded from
    std::string error;     // why the last load() failed; empty otherwise

    ImageView(void);
    ~ImageView(void);

    void setRenderer(SDL_Renderer* renderer);

    // Replaces the current image with the PNG file at `path`. On failure the
    // old image is dropped and `error` says why.
    bool load(const std::string& path);

    // Reads the current image from its file again. Needed after the graphics
    // device was reset, which leaves the texture unusable. Returns false when
    // no image was loaded, or when the file can no longer be read.
    bool reload(void);

    void clear(void);
};

#endif // IMAGE_VIEW_HPP
