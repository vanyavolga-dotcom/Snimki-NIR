#pragma once
#include "baseline.hpp"
#include <opencv2/features2d.hpp>
#include <opencv2/calib3d.hpp>
#include <algorithm>
#include <cmath>
#include <numeric>

struct Registration {
    cv::Mat matrix;
    int matches = 0, inliers = 0;
    std::string status = "insufficient_matches";
};

inline Registration registerPair(const cv::Mat& first, const cv::Mat& second) {
    Registration r;
    if(std::min(first.rows,first.cols)<64) return r;
    cv::Mat a, b, da, db;
    cv::cvtColor(first, a, cv::COLOR_BGR2GRAY);
    cv::cvtColor(second, b, cv::COLOR_BGR2GRAY);
    cv::equalizeHist(a,a); cv::equalizeHist(b,b);
    auto orb = cv::ORB::create(3200);
    std::vector<cv::KeyPoint> ka,kb;
    orb->detectAndCompute(a,cv::noArray(),ka,da);
    orb->detectAndCompute(b,cv::noArray(),kb,db);
    if (da.rows < 2 || db.rows < 2) return r;
    cv::BFMatcher matcher(cv::NORM_HAMMING);
    std::vector<std::vector<cv::DMatch>> forward;
    std::vector<cv::DMatch> reverse;
    matcher.knnMatch(db,da,forward,2);
    matcher.match(da,db,reverse);
    std::vector<cv::Point2f> src,dst;
    for (const auto& pair: forward) {
        if (pair.size()!=2) continue;
        auto m=pair[0];
        if (m.distance < .75f*pair[1].distance && reverse[m.trainIdx].trainIdx==m.queryIdx) {
            src.push_back(kb[m.queryIdx].pt);
            dst.push_back(ka[m.trainIdx].pt);
        }
    }
    r.matches=int(src.size());
    if (r.matches<12) return r;
    cv::Mat in;
    cv::Mat transform=cv::estimateAffine2D(src,dst,in,cv::RANSAC,2.5,2500,.995,10);
    if (transform.empty()) return r;
    r.inliers=cv::countNonZero(in);
    std::vector<cv::Point2f> anchors;
    for (int i=0;i<r.matches;++i) if(in.at<uchar>(i)) anchors.push_back(dst[i]);
    r.status="unreliable_fit";
    if (r.inliers<12 || r.inliers<.45*r.matches) return r;
    auto span=cv::boundingRect(anchors);
    if(span.width < .25*a.cols || span.height < .25*a.rows) return r;
    auto matrix=transform(cv::Rect(0,0,2,2));
    cv::Mat scales; cv::SVD::compute(matrix,scales);
    if(cv::determinant(matrix)<=0 || scales.at<double>(0)>1.35 || scales.at<double>(1)<.70) return r;
    std::vector<cv::Point2f> corners={{0,0},{float(a.cols-1),0},{0,float(a.rows-1)},{float(a.cols-1),float(a.rows-1)}}, moved;
    cv::transform(corners,moved,transform);
    double shift=0;
    for(size_t i=0;i<corners.size();++i) shift=std::max(shift,cv::norm(moved[i]-corners[i]));
    if(shift>.28*std::hypot(a.cols,a.rows)) return r;
    if(shift<.75) {r.status="already_aligned";return r;}
    r.status="applied"; r.matrix=transform;
    return r;
}

struct Normalization {
    cv::Vec3d gain{1,1,1}, offset{0,0,0};
    int samples=0;
    bool applied=false;
};

inline float quantile(std::vector<float> values,double fraction) {
    size_t i=size_t((values.size()-1)*fraction);
    std::nth_element(values.begin(),values.begin()+i,values.end());
    return values[i];
}

inline Normalization normalizePif(const cv::Mat& ref, cv::Mat& current,const cv::Mat& valid) {
    Normalization fit;
    std::vector<cv::Point> points;
    std::vector<float> refValues[3],newValues[3];
    int stride=std::max(1,int(std::ceil(std::sqrt(double(ref.total())/60000))));
    for(int y=0;y<ref.rows;y+=stride) for(int x=0;x<ref.cols;x+=stride) {
        if(!valid.at<uchar>(y,x)) continue;
        auto a=ref.at<cv::Vec3b>(y,x), b=current.at<cv::Vec3b>(y,x);
        points.emplace_back(x,y);
        for(int c=0;c<3;c++){refValues[c].push_back(a[c]);newValues[c].push_back(b[c]);}
    }
    if(points.size()<80) return fit;
    cv::Vec3d slope,offset;
    for(int c=0;c<3;c++){
        double low=quantile(newValues[c],.1), range=quantile(newValues[c],.9)-low;
        double lowRef=quantile(refValues[c],.1);
        slope[c]=range>=4?std::clamp((quantile(refValues[c],.9)-lowRef)/range,.4,2.5):1;
        offset[c]=quantile(refValues[c],.5)-slope[c]*quantile(newValues[c],.5);
    }
    std::vector<float> residuals;
    for(size_t i=0;i<points.size();++i) {
        double sum=0;
        for(int c=0;c<3;c++) sum+=std::pow(refValues[c][i]-slope[c]*newValues[c][i]-offset[c],2);
        residuals.push_back(float(sum));
    }
    float limit=quantile(residuals,.55);
    cv::Vec3d sx{},sy{},sxx{},sxy{};
    for(size_t i=0;i<points.size();i++) if(residuals[i]<=limit){
        ++fit.samples;
        for(int c=0;c<3;c++){
            double x=newValues[c][i],y=refValues[c][i];
            sx[c]+=x;sy[c]+=y;sxx[c]+=x*x;sxy[c]+=x*y;
        }
    }
    std::vector<cv::Mat> channels;
    cv::split(current,channels);
    for(int c=0;c<3;c++){
        double n=fit.samples,variance=sxx[c]/n-std::pow(sx[c]/n,2);
        if(variance>=16) fit.gain[c]=std::clamp((sxy[c]/n-sx[c]*sy[c]/(n*n))/variance,.4,2.5);
        fit.offset[c]=sy[c]/n-fit.gain[c]*sx[c]/n;
        channels[c].convertTo(channels[c],CV_8U,fit.gain[c],fit.offset[c]);
    }
    cv::merge(channels,current); fit.applied=true;
    return fit;
}

inline cv::Mat smoothColor(const cv::Mat& image) {
    cv::Mat result;
    cv::medianBlur(image,result,5); cv::GaussianBlur(result,result,{5,5},0);
    return result;
}

inline cv::Mat colorDistance(const cv::Mat& first, const cv::Mat& second){
    cv::Mat delta;
    cv::absdiff(smoothColor(first),smoothColor(second),delta);
    cv::Mat score(delta.size(),CV_8U);
    for(int y=0;y<delta.rows;y++) for(int x=0;x<delta.cols;x++){
        cv::Vec3f d=delta.at<cv::Vec3b>(y,x);
        score.at<uchar>(y,x)=cv::saturate_cast<uchar>(std::sqrt(d.dot(d)/3.f));
    }
    return score;
}

inline cv::Mat segment(const cv::Mat& difference,const cv::Mat& valid,double& threshold){
    cv::Mat histogramInput(1,cv::countNonZero(valid),CV_8U);
    int i=0;
    for(int y=0;y<difference.rows;y++) for(int x=0;x<difference.cols;x++)
        if(valid.at<uchar>(y,x)) histogramInput.at<uchar>(0,i++)=difference.at<uchar>(y,x);
    cv::Mat ignored,mask;
    threshold=cv::threshold(histogramInput,ignored,0,255,cv::THRESH_BINARY|cv::THRESH_OTSU);
    // Interpolation and conversion to 8 bits can change even invariant pixels by one level.
    threshold=std::max(2.0,threshold);
    cv::threshold(difference,mask,threshold,255,cv::THRESH_BINARY);
    mask.setTo(0,valid==0);
    auto kernel=cv::getStructuringElement(cv::MORPH_RECT,{3,3});
    cv::morphologyEx(mask,mask,cv::MORPH_OPEN,kernel);
    cv::morphologyEx(mask,mask,cv::MORPH_CLOSE,kernel);
    mask.setTo(0,valid==0);
    return mask;
}
