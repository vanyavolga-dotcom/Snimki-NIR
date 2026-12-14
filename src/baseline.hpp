#pragma once
#include <opencv2/imgproc.hpp>
#if CV_VERSION_MAJOR >= 5
#include <opencv2/geometry.hpp>
#endif
#include <vector>

struct Params {
    int medianKernel = 5;
    int gaussianKernel = 5;
    int morphKernel = 3;
    int minContourArea = 100;
    bool useHistogramEqualization = true;
    bool useOtsu = true;
    int manualThreshold = 30;
};

static bool isOddPositive(int x) {
    return x > 0 && (x % 2 == 1);
}

cv::Mat preprocessGray(const cv::Mat& bgr, const Params& p) {
    cv::Mat gray;
    cv::cvtColor(bgr, gray, cv::COLOR_BGR2GRAY);

    if (p.useHistogramEqualization) {
        cv::equalizeHist(gray, gray);
    }

    if (isOddPositive(p.medianKernel) && p.medianKernel >= 3) {
        cv::medianBlur(gray, gray, p.medianKernel);
    }

    if (isOddPositive(p.gaussianKernel) && p.gaussianKernel >= 3) {
        cv::GaussianBlur(gray, gray, cv::Size(p.gaussianKernel, p.gaussianKernel), 0.0);
    }

    return gray;
}

cv::Mat buildChangeMask(const cv::Mat& gray1, const cv::Mat& gray2, const Params& p, cv::Mat& diffOut) {
    cv::absdiff(gray1, gray2, diffOut);

    cv::Mat mask;
    if (p.useOtsu) {
        cv::threshold(diffOut, mask, 0, 255, cv::THRESH_BINARY | cv::THRESH_OTSU);
    }
    else {
        cv::threshold(diffOut, mask, p.manualThreshold, 255, cv::THRESH_BINARY);
    }

    cv::Mat kernel = cv::getStructuringElement(
        cv::MORPH_RECT,
        cv::Size(p.morphKernel, p.morphKernel)
    );

    cv::morphologyEx(mask, mask, cv::MORPH_OPEN, kernel);
    cv::morphologyEx(mask, mask, cv::MORPH_CLOSE, kernel);

    return mask;
}

cv::Mat drawDetectedChanges(const cv::Mat& src, const cv::Mat& mask, const Params& p) {
    std::vector<std::vector<cv::Point>> contours;
    cv::findContours(mask.clone(), contours, cv::RETR_EXTERNAL, cv::CHAIN_APPROX_SIMPLE);

    cv::Mat result = src.clone();

    for (const auto& contour : contours) {
        double area = cv::contourArea(contour);
        if (area < p.minContourArea) {
            continue;
        }

        cv::Rect box = cv::boundingRect(contour);
        cv::rectangle(result, box, cv::Scalar(0, 0, 255), 2);
    }

    return result;
}

