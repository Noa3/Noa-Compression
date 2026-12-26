#!/bin/sh
# Build texenc against the encoders in a Godot-Noa checkout: build.sh <godot-noa-dir> <out>
G=$1/thirdparty
g++ -O2 -std=c++17 -DASTCENC_SSE=0 -DASTCENC_AVX=0 -DASTCENC_POPCNT=0 -DASTCENC_F16C=0 -DASTCENC_NEON=0 \
 -I$G/cvtt -I$G/etcpak -I$G/astcenc -o $2 $(dirname $0)/texenc.cpp \
 $G/cvtt/ConvectionKernels_API.cpp $G/cvtt/ConvectionKernels_ETC.cpp $G/cvtt/ConvectionKernels_BC67.cpp \
 $G/cvtt/ConvectionKernels_IndexSelector.cpp $G/cvtt/ConvectionKernels_BC6H_IO.cpp $G/cvtt/ConvectionKernels_S3TC.cpp \
 $G/cvtt/ConvectionKernels_BC7_PrioData.cpp $G/cvtt/ConvectionKernels_SingleFile.cpp $G/cvtt/ConvectionKernels_BCCommon.cpp \
 $G/cvtt/ConvectionKernels_Util.cpp $G/etcpak/ProcessDxtc.cpp $G/etcpak/ProcessRGB.cpp $G/etcpak/Tables.cpp $G/etcpak/Dither.cpp \
 $(ls $G/astcenc/astcenc_*.cpp | grep -v diagnostic_trace) -lpthread
