#pragma once

#include <optional>

#include <projectV/core/textureLoader.hpp>

namespace projectv::engine
{
    /**
     * @brief Texture loader for KTX2 files, based on libktx.
     *
     * Loads the .ktx2 files written by the build-time texture cooking
     * (cmake/CookTextures.cmake): 2D textures and cubemaps with their full
     * mip chain. Zstandard / ZLIB supercompression is inflated while
     * loading. Supported formats:
     * - R8G8B8A8_UNORM / R8G8B8A8_SRGB      -> TextureFormat::R8G8B8A8_UNorm / R8G8B8A8_SRGB
     * - R16G16B16A16_SFLOAT                 -> TextureFormat::R16G16B16A16_Float
     * - R32G32B32A32_SFLOAT                 -> TextureFormat::R32G32B32A32_Float
     * - E5B9G9R9_UFLOAT_PACK32              -> TextureFormat::E5B9G9R9_UFloat
     * - ASTC_4x4_UNORM / ASTC_4x4_SRGB      -> TextureFormat::ASTC_4x4_UNorm / ASTC_4x4_SRGB
     *
     * @note Basis Universal files (BasisLZ / UASTC) need transcoding, which
     *       this loader does not do; loading one fails. So do array and 3D
     *       textures, which core::Texture cannot describe.
     *
     * @note The data is used as stored in the file:
     *       TextureLoadParams::bFlipVertical and bGenerateMipmaps are ignored.
     */
    class KtxTextureLoader : public projectv::core::ITextureLoader
    {
    public:
        /**
         * @brief Load a KTX2 texture.
         *
         * Reads params.path and copies every mip level and layer into
         * Texture::data. Texture::desc gives the size, format, type
         * (Texture2D or CubeMap), mip level and layer counts, and where
         * each image is (TextureDesc::mipLevelOffsets, layerSizes).
         * Texture::id is left at its default value; it is not assigned by
         * the loader.
         *
         * @param params Texture loading parameters; only the path is used.
         *
         * @return The loaded Texture on success; otherwise std::nullopt.
         */
        std::optional<projectv::core::Texture> loadTexture(const projectv::core::TextureLoadParams& params) override;
    };
}
