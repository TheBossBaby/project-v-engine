#include <cstddef>
#include <cstdint>
#include <format>
#include <memory>
#include <optional>
#include <string>
#include <string_view>

#include <ktx.h>

#include <projectV/core/texture.hpp>

#include <projectV/engine/resource/ktxTextureLoader.hpp>
#include <projectV/engine/logging/log.hpp>

namespace projectv::engine
{
    namespace
    {
        /// Destroys a ktxTexture2 created by libktx.
        struct KtxTextureDeleter
        {
            void operator()(ktxTexture2* texture) const { ktxTexture2_Destroy(texture); }
        };

        using KtxTexturePtr = std::unique_ptr<ktxTexture2, KtxTextureDeleter>;

        /**
         * @brief VkFormat values used in the KTX2 header's vkFormat field.
         *
         * The KTX2 format stores Vulkan's VkFormat numbers. They are listed
         * here so the engine does not depend on the Vulkan headers.
         */
        enum VkFormatValue : std::uint32_t
        {
            VkFormatR8G8B8A8Unorm        = 37,
            VkFormatR8G8B8A8Srgb         = 43,
            VkFormatR16G16B16A16Sfloat   = 97,
            VkFormatR32G32B32A32Sfloat   = 109,
            VkFormatE5B9G9R9UfloatPack32 = 123,
            VkFormatAstc4x4UnormBlock    = 157,
            VkFormatAstc4x4SrgbBlock     = 158,
        };

        /// Returns the core format matching a KTX2 vkFormat, or std::nullopt if there is none.
        std::optional<projectv::core::TextureFormat> toTextureFormat(std::uint32_t vkFormat)
        {
            using projectv::core::TextureFormat;

            switch (vkFormat)
            {
                case VkFormatR8G8B8A8Unorm:        return TextureFormat::R8G8B8A8_UNorm;
                case VkFormatR8G8B8A8Srgb:         return TextureFormat::R8G8B8A8_SRGB;
                case VkFormatR16G16B16A16Sfloat:   return TextureFormat::R16G16B16A16_Float;
                case VkFormatR32G32B32A32Sfloat:   return TextureFormat::R32G32B32A32_Float;
                case VkFormatE5B9G9R9UfloatPack32: return TextureFormat::E5B9G9R9_UFloat;
                case VkFormatAstc4x4UnormBlock:    return TextureFormat::ASTC_4x4_UNorm;
                case VkFormatAstc4x4SrgbBlock:     return TextureFormat::ASTC_4x4_SRGB;
                default:                           return std::nullopt;
            }
        }

        /// Logs why a texture could not be loaded. @p reason ends with a full
        /// stop, like the messages from ktxErrorString().
        void logLoadError(const std::string& path, std::string_view reason)
        {
            LogError(std::format("KtxTextureLoader: failed to load '{}': {}", path, reason));
        }
    }

    std::optional<projectv::core::Texture> KtxTextureLoader::loadTexture(const projectv::core::TextureLoadParams& params)
    {
        if (params.path.empty())
        {
            LogError("KtxTextureLoader: texture path is empty.");
            return std::nullopt;
        }

        const std::string& path = params.path;

        // Read only the header and metadata here; the image data is loaded
        // straight into Texture::data below, which saves a copy.
        ktxTexture2* rawTexture = nullptr;
        KTX_error_code result = ktxTexture2_CreateFromNamedFile(path.c_str(), KTX_TEXTURE_CREATE_NO_FLAGS, &rawTexture);
        if (result != KTX_SUCCESS)
        {
            logLoadError(path, ktxErrorString(result));
            return std::nullopt;
        }
        KtxTexturePtr ktx(rawTexture);

        if (ktxTexture2_NeedsTranscoding(ktx.get()))
        {
            logLoadError(path, "Basis Universal (BasisLZ / UASTC) data needs transcoding, which is not supported.");
            return std::nullopt;
        }

        if (ktx->numDimensions != 2 || ktx->isArray || ktx->baseDepth > 1)
        {
            logLoadError(path, "only 2D textures and cubemaps are supported, not 1D, 3D or array textures.");
            return std::nullopt;
        }

        const std::optional<projectv::core::TextureFormat> format = toTextureFormat(ktx->vkFormat);
        if (!format)
        {
            logLoadError(path, std::format("unsupported vkFormat {}.", ktx->vkFormat));
            return std::nullopt;
        }

        if (params.bFlipVertical)
        {
            LogWarn(std::format("KtxTextureLoader: '{}' is not flipped; bFlipVertical is ignored for KTX2 files.", path));
        }

        // numFaces is 6 for a cubemap and 1 otherwise; core::Texture stores
        // cubemap faces as layers.
        const std::uint32_t mipLevels = ktx->numLevels;
        const std::uint32_t layers    = ktx->numFaces;

        projectv::core::Texture texture;
        texture.desc        = projectv::core::TextureDesc(mipLevels, layers);
        texture.desc.width  = ktx->baseWidth;
        texture.desc.height = ktx->baseHeight;
        texture.desc.format = *format;
        texture.desc.usage  = projectv::core::TextureUsage::Sampled;
        texture.desc.type   = ktx->isCubemap ? projectv::core::TextureType::CubeMap
                                             : projectv::core::TextureType::Texture2D;

        // Load (and inflate, if supercompressed) every image into Texture::data.
        // libktx then describes the inflated data, so the offsets below are
        // offsets into Texture::data.
        texture.data.resize(ktxTexture_GetDataSizeUncompressed(ktxTexture(ktx.get())));

        result = ktxTexture2_LoadImageData(ktx.get(), texture.data.data(), texture.data.size());
        if (result != KTX_SUCCESS)
        {
            logLoadError(path, ktxErrorString(result));
            return std::nullopt;
        }
        texture.data.resize(ktxTexture_GetDataSize(ktxTexture(ktx.get())));

        for (std::uint32_t level = 0; level < mipLevels; ++level)
        {
            ktx_size_t levelOffset = 0;
            result = ktxTexture_GetImageOffset(ktxTexture(ktx.get()), level, 0, 0, &levelOffset);
            if (result != KTX_SUCCESS)
            {
                logLoadError(path, ktxErrorString(result));
                return std::nullopt;
            }

            texture.desc.mipLevelOffsets[level] = levelOffset;
            texture.desc.layerSizes[level]      = ktxTexture_GetImageSize(ktxTexture(ktx.get()), level);
        }

        LogInfo(std::format("KtxTextureLoader: loaded '{}' ({}x{}, {} mip level(s), {} layer(s), vkFormat {}).",
            path, texture.desc.width, texture.desc.height, mipLevels, layers, ktx->vkFormat));

        return texture;
    }
}
