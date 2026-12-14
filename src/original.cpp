#include <opencv2/opencv.hpp>
#include <iostream>
#include <string>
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

int main(int argc, char** argv) {
    if (argc < 3) {
        std::cerr << "Usage: change_detection <image1> <image2>\n";
        return 1;
    }

    const std::string imagePath1 = argv[1];
    const std::string imagePath2 = argv[2];

    Params params;

    cv::Mat img1 = cv::imread(imagePath1, cv::IMREAD_COLOR);
    cv::Mat img2 = cv::imread(imagePath2, cv::IMREAD_COLOR);

    if (img1.empty() || img2.empty()) {
        std::cerr << "Error: failed to load one or both images.\n";
        return 1;
    }

    if (img1.size() != img2.size()) {
        cv::resize(img2, img2, img1.size(), 0.0, 0.0, cv::INTER_LINEAR);
    }

    cv::Mat gray1 = preprocessGray(img1, params);
    cv::Mat gray2 = preprocessGray(img2, params);

    cv::Mat diff;
    cv::Mat mask = buildChangeMask(gray1, gray2, params, diff);
    cv::Mat result = drawDetectedChanges(img1, mask, params);

    if (!cv::imwrite("diff.png", diff)) {
        std::cerr << "Warning: failed to save diff.png\n";
    }
    if (!cv::imwrite("mask.png", mask)) {
        std::cerr << "Warning: failed to save mask.png\n";
    }
    if (!cv::imwrite("result.png", result)) {
        std::cerr << "Warning: failed to save result.png\n";
    }

    std::cout << "Done.\n";
    std::cout << "Saved files:\n";
    std::cout << "  diff.png\n";
    std::cout << "  mask.png\n";
    std::cout << "  result.png\n";

    return 0;
}