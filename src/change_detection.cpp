#include "methods.hpp"
#include <opencv2/imgcodecs.hpp>
#include <chrono>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <set>
namespace fs=std::filesystem;

cv::Mat load(const fs::path& path,int flags){
    std::ifstream input(path,std::ios::binary|std::ios::ate);
    if(!input || input.tellg()<=0 || input.tellg()>256LL*1024*1024)
        throw std::runtime_error("Cannot read input file (limit 256 MB).");
    std::vector<uchar> bytes(size_t(input.tellg()));
    input.seekg(0); input.read(reinterpret_cast<char*>(bytes.data()),bytes.size());
    cv::Mat result=cv::imdecode(bytes,flags);
    if(result.empty() || result.total()>32000000) throw std::runtime_error("Invalid image or over 32 megapixels.");
    return result;
}

void save(const fs::path& path,const cv::Mat& image){
    std::vector<uchar> bytes;
    if(!cv::imencode(".png",image,bytes)) throw std::runtime_error("PNG encoding failed.");
    std::ofstream out(path,std::ios::binary);
    out.exceptions(std::ios::badbit|std::ios::failbit);
    out.write(reinterpret_cast<const char*>(bytes.data()),bytes.size());out.close();
}

void analyze(const fs::path& p1,const fs::path& p2,const fs::path& truth,
             const std::string& mode,const fs::path& out){
    const Params params;
    cv::Mat a=load(p1,cv::IMREAD_COLOR), b=load(p2,cv::IMREAD_COLOR);
    cv::Mat reference;
    if(!truth.empty()){
        reference=load(truth,cv::IMREAD_GRAYSCALE);
        if(reference.size()!=a.size()) throw std::runtime_error("Reference size must match first image.");
        if(cv::countNonZero((reference!=0)&(reference!=1)&(reference!=255)))
            throw std::runtime_error("Reference must contain only 0 and 1 or 255.");
        reference=reference>0;
    }
    bool resized=b.size()!=a.size();
    if(resized) cv::resize(b,b,a.size(),0,0,cv::INTER_LINEAR);
    cv::Mat valid(a.size(),CV_8U,cv::Scalar(255));
    Registration reg; reg.status="off";
    if(mode=="orb" || mode=="combined"){
        reg=registerPair(a,b);
        if(!reg.matrix.empty()){
            cv::Mat aligned, coverage;
            cv::warpAffine(b,aligned,reg.matrix,a.size(),cv::INTER_LINEAR,cv::BORDER_REPLICATE);
            b=aligned;
            cv::warpAffine(valid,coverage,reg.matrix,a.size(),cv::INTER_LINEAR,cv::BORDER_CONSTANT);
            cv::erode(coverage==255,valid,cv::getStructuringElement(cv::MORPH_RECT,{19,19}),
                      {-1,-1},1,cv::BORDER_CONSTANT,cv::Scalar(255));
            if(!cv::countNonZero(valid)) throw std::runtime_error("No common field after registration.");
        }
    }
    Normalization fit;
    bool pif=mode=="pif" || mode=="combined";
    if(pif) fit=normalizePif(a,b,valid);
    cv::Mat diff,mask;
    if(mode=="cva" || mode=="combined"){
        diff=colorDistance(a,b);
    }else{
        Params grayParams=params;
        grayParams.useHistogramEqualization=!pif;
        auto first=preprocessGray(a,grayParams),second=preprocessGray(b,grayParams);
        if(mode=="baseline") mask=buildChangeMask(first,second,params,diff);
        else cv::absdiff(first,second,diff);
    }
    double threshold=0;
    if(mask.empty()) mask=segment(diff,valid,threshold);
    else {cv::Mat ignored;threshold=cv::threshold(diff,ignored,0,255,cv::THRESH_BINARY|cv::THRESH_OTSU);}
    diff.setTo(0,valid==0);
    cv::Mat result=drawDetectedChanges(a,mask,params);
    save(out/"diff.png",diff);save(out/"mask.png",mask);save(out/"result.png",result);
    save(out/"valid.png",valid);save(out/"registered.png",b);
    cv::FileStorage log("",cv::FileStorage::WRITE|cv::FileStorage::MEMORY|cv::FileStorage::FORMAT_JSON);
    log<<"mode"<<mode<<"opencv"<<CV_VERSION<<"width"<<a.cols<<"height"<<a.rows
       <<"resized"<<int(resized)<<"registration"<<reg.status<<"matches"<<reg.matches<<"inliers"<<reg.inliers;
    if(!reg.matrix.empty()) log<<"affine"<<reg.matrix;
    log<<"pifApplied"<<int(fit.applied)<<"pifSamples"<<fit.samples<<"gainBGR"<<fit.gain<<"offsetBGR"<<fit.offset
       <<"threshold"<<threshold<<"validPixels"<<cv::countNonZero(valid)<<"changedPixels"<<cv::countNonZero(mask);
    if(!reference.empty()){
        int tp=cv::countNonZero(mask&reference&valid);
        int fp=cv::countNonZero(mask&~reference&valid),fn=cv::countNonZero(~mask&reference&valid);
        log<<"tp"<<tp<<"fp"<<fp<<"fn"<<fn<<"tn"<<(cv::countNonZero(valid)-tp-fp-fn);
        if(tp+fp+fn>0) log<<"F1"<<double(2*tp)/(2*tp+fp+fn)<<"IoU"<<double(tp)/(tp+fp+fn);
    }
    std::ofstream meta(out/"report.json",std::ios::binary);
    meta.exceptions(std::ios::badbit|std::ios::failbit); meta<<log.releaseAndGetString();meta.close();
}

int wmain(int argc,wchar_t** argv){
    fs::path stage;
    try {
        if(argc<3 || (argc-3)%2) throw std::runtime_error(
            "Usage: change_detection BEFORE AFTER [--mode baseline|orb|pif|cva|combined] [--out NEW_FOLDER] [--reference MASK]");
        fs::path first=fs::absolute(argv[1]),second=fs::absolute(argv[2]),target,truth;
        std::string mode="baseline";
        for(int i=3;i<argc;i+=2){
            std::wstring key=argv[i];
            if(key==L"--mode") mode=fs::path(argv[i+1]).string();
            else if(key==L"--out") target=fs::absolute(argv[i+1]);
            else if(key==L"--reference") truth=fs::absolute(argv[i+1]);
            else throw std::runtime_error("Unknown option.");
        }
        const std::set<std::string> modes={"baseline","orb","pif","cva","combined"};
        if(!modes.count(mode)) throw std::runtime_error("Unknown method.");
        if(!target.empty() && fs::exists(target)) throw std::runtime_error("Output folder already exists. Choose a new name.");
        auto parent=target.empty()?fs::current_path():target.parent_path();
        fs::create_directories(parent);
        auto candidate=parent/("cd-stage-"+std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
        if(!fs::create_directory(candidate)) throw std::runtime_error("Cannot create output folder.");
        stage=candidate;
        cv::setNumThreads(2);cv::setRNGSeed(2026);
        analyze(first,second,truth,mode,stage);
        if(!target.empty()) fs::rename(stage,target);
        else {
            std::vector<fs::path> names;
            for(const auto& item:fs::directory_iterator(stage)){
                fs::path dest=parent/item.path().filename();
                if(fs::exists(dest) && (!fs::is_regular_file(dest) || fs::equivalent(first,dest) ||
                   fs::equivalent(second,dest) || (!truth.empty()&&fs::equivalent(truth,dest))))
                    throw std::runtime_error("Output would replace an input or directory. Use --out.");
                names.push_back(item.path().filename());
            }
            auto backup=stage/"previous";fs::create_directory(backup);
            std::vector<fs::path> saved,published;
            try{
                for(const auto& n:names){
                    if(fs::exists(parent/n)){fs::rename(parent/n,backup/n);saved.push_back(n);}
                    fs::rename(stage/n,parent/n);published.push_back(n);
                }
            }catch(...){
                for(const auto& n:published) fs::remove(parent/n);
                for(const auto& n:saved) fs::rename(backup/n,parent/n);
                throw;
            }
            fs::remove_all(stage);
        }
        stage.clear();std::cout<<"OK\n";return 0;
    }catch(const std::exception& e){
        if(!stage.empty()){std::error_code ec;fs::remove_all(stage,ec);}
        std::cerr<<e.what()<<"\n";return 1;
    }
}
