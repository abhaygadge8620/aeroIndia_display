/*
 * bgra_image_load for ahrs_object_renderer: cv::imread(IMREAD_UNCHANGED) as in
 * ahrs_onject_renderer.py, converted to 8-bit BGRA (alpha 255 when absent).
 */
#include <opencv2/core.hpp>
#include <opencv2/imgcodecs.hpp>
#include <opencv2/imgproc.hpp>

#include <cstring>
#include <exception>

extern "C" {
#include "ahrs_object_renderer.h"
}

extern "C" bool bgra_image_load(const char *path, BgraImage *image)
{
    if (image == NULL)
        return false;
    std::memset(image, 0, sizeof(*image));
    if (path == NULL || path[0] == '\0')
        return false;
    try
    {
        cv::Mat source = cv::imread(path, cv::IMREAD_UNCHANGED);
        if (source.empty())
            return false;
        if (source.depth() != CV_8U)
        {
            /* 16-bit PNGs: scale to 8 bit like a display would. */
            double scale = source.depth() == CV_16U ? 1.0 / 257.0 : 1.0;
            source.convertTo(source, CV_8U, scale);
        }
        cv::Mat bgra;
        switch (source.channels())
        {
        case 1:
            cv::cvtColor(source, bgra, cv::COLOR_GRAY2BGRA);
            break;
        case 3:
            cv::cvtColor(source, bgra, cv::COLOR_BGR2BGRA);
            break;
        case 4:
            bgra = source;
            break;
        default:
            return false;
        }
        if (!bgra_image_alloc(image, bgra.cols, bgra.rows))
            return false;
        for (int y = 0; y < bgra.rows; ++y)
            std::memcpy(image->pixels + (size_t)y * image->stride, bgra.ptr<unsigned char>(y),
                        (size_t)bgra.cols * 4U);
        return true;
    }
    catch (const std::exception &)
    {
        bgra_image_free(image);
        return false;
    }
}
