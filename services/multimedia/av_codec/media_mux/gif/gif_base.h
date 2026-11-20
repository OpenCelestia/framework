// SPDX-License-Identifier: Apache-2.0
/*
 * Copyright (C) 2025 Guangzhou Anyka Microelectronics Co., Ltd.
 *
 * This file is part of Celestia/framework/services/multimedia.
 *
 * GIF format base definitions and structures.
 * - Defines GIF file format structures and constants.
 * - Provides type definitions for GIF parsing and encoding.
 */

#ifndef FRAMEWORK_GIF_BASE_H
#define FRAMEWORK_GIF_BASE_H

#include <sys/cdefs.h>

#include "content_base.h"
#include "video_base.h"

__BEGIN_DECLS

#define GIF_FILE_NAME_SUFFIX_UPPER                     ".GIF"              // Upper case GIF file suffix
#define GIF_FILE_NAME_SUFFIX_LOWER                     ".gif"              // Lower case GIF file suffix
#define GIF_FILE_NAME_SUFFIX_LEN                       4                    // Length of GIF file suffix
#define GIF_FILE_FORMAT_STRING                         "GIF"               // GIF file format string
#define GIF_FILE_VERSION_87A                          "87a"               // GIF version 87a
#define GIF_FILE_VERSION_89A                          "89a"               // GIF version 89a
#define FILE_FORMAT_STRING_MAX                        3                    // Maximum file format string length
#define FORMAT_STRING_LENGTH                          CONTENT_STRING_MIN  // Format string length
#define COLOR_TABLE_MAX_SIZE                          256                 // Maximum color table size
#define PROCESS_COLORS                                0xaa000000          // Internal flag that the color table needs to be processed
#define INVALID_FRAME                                 (-1)                // Internal flag that a frame is invalid/unprocessed
#define TRANSPARENT_COLOR_VALUE                       0x00                // Alpha value of transparent color
#define OPAQUE_COLOR_VALUE                            0xFF                // Alpha value of opaque color
#define FRAME_COMBINE                                 1                    // GIF frame combine flag
#define FRAME_CLEAR                                   2                    // GIF frame clear flag
#define FRAME_RESTORE                                 3                    // GIF frame restore flag
#define FRAME_QUIRKS_RESTORE                          4                    // GIF frame quirks restore flag
#define IMAGE_SEPARATOR                               0x2C                // Image separator byte
#define INTERLACE_MASK                                0x40                // Interlace mask
#define COLOR_TABLE_MASK                              0x80                // Color table mask
#define COLOR_TABLE_SIZE_MASK                         0x07                // Color table size mask
#define EXTENSION_INTRODUCER                          0x21                // Extension introducer byte
#define APPLICATION_EXTENSION                         0xFF                // Application extension byte
#define GRAPHIC_CONTROL_EXTENSION                     0xF9                // Graphic control extension byte
#define DISPOSAL_MASK                                 0x1C                // Disposal mask
#define TRANSPARENCY_MASK                             0x01                // Transparency mask
#define COMMENT_EXTENSION                             0xFE                // Comment extension byte
#define PLAIN_TEXT_EXTENSION                          0x01                // Plain text extension byte
#define BLOCK_TERMINATOR                              0x00                // Block terminator byte
#define STREAM_TRAILER                                0x3B                // Stream trailer byte
#define STANDARD_HEADER_SIZE                          13                 // Standard GIF header size


/**
 * @brief GIF file header structure.
 * @details 6-byte GIF file header:
 *   +0  3CHARS  Signature ('GIF')
 *   +3  3CHARS  Version ('87a' or '89a')
 */
typedef struct header {
    uint8_t bSignature[3];                  /**< Signature ('GIF') */
    uint8_t bVersion[3];                    /**< Version ('87a' or '89a') */
}
#ifdef  __GNUC__
__attribute__((packed))
#endif
header_t;

/**
 * @brief Logical screen descriptor structure.
 * @details 7-byte Logical Screen Descriptor:
 *   +0  SHORT   Logical Screen Width
 *   +2  SHORT   Logical Screen Height
 *   +4  CHAR    __Packed Fields__
 *               1 BIT     Global Color Table Flag
 *               3 BITS    Color Resolution
 *               1 BIT     Sort Flag
 *               3 BITS    Size of Global Color Table
 *   +5  CHAR    Background Color Index
 *   +6  CHAR    Pixel Aspect Ratio
 */
typedef struct screen_descriptor {
    uint16_t wWidth;                         /**< Logical screen width */
    uint16_t wHeight;                        /**< Logical screen height */
    struct {
        uint8_t GlobalColorTableSzie  : 3;  /**< Size of global color table */
        uint8_t SortFlag              : 1;  /**< Sort flag */
        uint8_t ColorResolution       : 3;  /**< Color resolution */
        uint8_t GlobalColorTableFlag  : 1;  /**< Global color table flag */
    } bPackedField;                         /**< Packed fields */
    uint8_t bBackgroundColorIndex;          /**< Background color index */
    uint8_t bPixelAspectRatio;              /**< Pixel aspect ratio */
}
#ifdef  __GNUC__
__attribute__((packed))
#endif
screen_descriptor_t;

/**
 * @brief Block terminator structure.
 * @details 1-byte+ Block Terminator (always 0):
 *   +0  CHAR    Block Terminator (always 0)
 */
typedef struct block_terminator {
    uint8_t bTerminator;                     /**< Block terminator (always 0) */
}
#ifdef  __GNUC__
__attribute__((packed))
#endif
block_terminator_t;

/**
 * @brief Application extension structure.
 * @details 14-byte+ Application Extension:
 *   +0  CHAR    Application Extension Label (always FFh)
 *   +1  CHAR    Block Size
 *   +2  8 CHARS Application Identifier
 *   +10 3 CHARS Application Authentication Code
 */
typedef struct application_extension {
    uint8_t bBlockSize;                      /**< Size of extension block (always 0Bh) */
    uint8_t bIdentifier[8];                /**< Application identifier */
    uint8_t bAuthentCode[3];                 /**< Application authentication code */
}
#ifdef  __GNUC__
__attribute__((packed))
#endif
application_extension_t;

/**
 * @brief Netscape 2.0 application extension structure.
 * @details 18-byte+ Netscape 2.0 Application Extension:
 *   +0  CHAR    Application Extension Label (always FFh)
 *   +1  CHAR    Block Size
 *   +2  8 CHARS Application Identifier(NETSCAPE)
 *   +10 3 CHARS Application Authentication Code(2.0)
 *   +13 CHAR    Sub-block data size
 *   +14 CHAR    Sub-block ID
 *   +15 SHORT   Loop count(0x0000 means infinite loop)
 *   CHAR        Block Terminator (always 0)
 */
typedef struct netscape_extension {
    uint8_t bSubBlockSize;                   /**< Sub-block data size */
    uint8_t bSubBlockId;                     /**< Sub-block data ID */
    uint16_t wLoopCount;                     /**< Loop count (0x0000 means infinite loop) */
    uint8_t bTerminator;                     /**< Block terminator (always 0) */
}
#ifdef  __GNUC__
__attribute__((packed))
#endif
netscape_extension_t;

/**
 * @brief Graphic control extension structure.
 * @details 7-byte Graphic Control Extension:
 *   +0  CHAR    Graphic Control Extension Label (always F9h)
 *   +1  CHAR    Block Size
 *   +2  CHAR    __Packed Fields__
 *               3 BITS   Reserved
 *               3 BITS   Disposal Method
 *               1 BIT    User Input Flag
 *               1 BIT    Transparent Color Flag
 *   +3  SHORT   Delay Time
 *   +5  CHAR    Transparent Color Index
 *   +6  CHAR    Block Terminator (always 0)
 */
typedef struct graphic_control {
    uint8_t bBlockSize;                      /**< Block size */
    struct {
        uint8_t Reserved              : 3;  /**< Reserved bits */
        uint8_t DisposalMethod        : 3;  /**< Disposal method */
        uint8_t UserInputFlag         : 1;  /**< User input flag */
        uint8_t TransparentColorFlag  : 1;  /**< Transparent color flag */
    } bPackedField;                         /**< Packed fields */
    uint16_t wDelayTime;                    /**< Delay time in hundredths of seconds */
    uint8_t bTransparentColorIndex;        /**< Transparent color index */
    uint8_t bTerminator;                   /**< Block terminator (always 0) */
}
#ifdef  __GNUC__
__attribute__((packed))
#endif
graphic_control_t;

/**
 * @brief Disposal method enumeration.
 */
typedef enum {
    DISPOSAL_UNSPECIFIED            = 0,    /**< Unspecified disposal method */
    DISPOSAL_NOT_DISPOSE,                    /**< Do not dispose */
    DISPOSAL_RESTORE_BACKGROUND,             /**< Restore to background */
    DISPOSAL_RESTORE_PREVIOUS,               /**< Restore to previous */
    DISPOSAL_MAX                              /**< Maximum disposal method value */
} disposal_t;

/**
 * @brief Image descriptor structure.
 * @details 10-byte Image Descriptor:
 *   +0  CHAR    Image Separator (0x2c)
 *   +1  SHORT   Image Left Position
 *   +3  SHORT   Image Top Position
 *   +5  SHORT   Width
 *   +7  SHORT   Height
 *   +9  CHAR    __Packed Fields__
 *               1 BIT    Local Color Table Flag
 *               1 BIT    Interlace Flag
 *               1 BIT    Sort Flag
 *               2 BITS   Reserved
 *               3 BITS   Size of Local Color Table
 */
typedef struct image_descriptor {
    uint16_t wLeft;                          /**< Image left position */
    uint16_t wTop;                           /**< Image top position */
    uint16_t wWidth;                         /**< Image width */
    uint16_t wHeight;                        /**< Image height */
    struct {
        uint8_t LocalColorTableSize   : 3;  /**< Size of local color table */
        uint8_t Reserved              : 2;  /**< Reserved bits */
        uint8_t SortFlag              : 1;  /**< Sort flag */
        uint8_t InterlaceFlag         : 1;  /**< Interlace flag */
        uint8_t LocalColorTableFlag   : 1;  /**< Local color table flag */
    } bPackedField;                         /**< Packed fields */
}
#ifdef  __GNUC__
__attribute__((packed))
#endif
image_descriptor_t;

/**
 * @brief Comment extension structure.
 * @details N-byte+ comment Extension:
 *   +0  CHAR    Comment Extension Label (always FEh)
 *   +1  CHAR    Block Size
 *   +2  N CHARS Comment Extension Data
 *   +6  CHAR    Block Terminator (always 0)
 */
typedef struct comment_extension {
    uint8_t bBlockSize;                      /**< Block size */
}
#ifdef  __GNUC__
__attribute__((packed))
#endif
comment_extension_t;

/**
 * @brief Plain text extension structure.
 * @details 15+N-byte Plain Text Extension:
 *   +0      CHAR    Plain Text Extension Label (always 0x01h)
 *   +1      CHAR    Block Size (always 0x0Ch)
 *   +2      SHORT   Text Grid Left Position
 *   +4      SHORT   Text Grid Top Position
 *   +6      SHORT   Text Grid Width
 *   +8      SHORT   Text Grid Height
 *   +10     CHAR    Character Cell Width
 *   +11     CHAR    Character Cell Height
 *   +12     CHAR    Text Foreground Color Index
 *   +13     CHAR    Text Background Color Index
 *   +14     N CHARS Text Data Block
 *   +14+N   CHAR    Block Terminator (always 0)
 */
typedef struct plain_text_extension {
    uint8_t bBlockSize;                      /**< Block size (always 0x0Ch) */
    uint16_t wTextGridLeft;                  /**< Text grid left position */
    uint16_t wTextGridTop;                   /**< Text grid top position */
    uint16_t wTextGridWidth;                 /**< Text grid width */
    uint16_t wTextGridHeight;                /**< Text grid height */
    uint8_t bCharCellWidth;                  /**< Character cell width */
    uint8_t bCharCellHeight;                 /**< Character cell height */
    uint8_t bForeColorIndex;                 /**< Text foreground color index */
    uint8_t bBackColorIndex;                 /**< Text background color index */
}
#ifdef  __GNUC__
__attribute__((packed))
#endif
plain_text_extension_t;

/**
 * @brief Image frame structure.
 */
typedef struct image_frame {
    image_descriptor_t ImageDescriptor;      /**< Image frame descriptor */
    uint8_t *LocalColorTable;                /**< Local color table */
    uint32_t FrameSize;                      /**< Size of image frame data */
    uint8_t *FrameData;                      /**< Image frame data */
    uint32_t index;                          /**< Index of image frame in GIF */
} image_frame_t;

__END_DECLS

#endif  /* FRAMEWORK_GIF_BASE_H */