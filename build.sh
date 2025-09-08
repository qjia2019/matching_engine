#!/bin/bash

# High-Performance C++ Matching Engine Build Script
# Usage: ./build.sh [clean|debug|release|test|benchmark]

set -e

PROJECT_ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
BUILD_DIR="$PROJECT_ROOT/build"
BUILD_TYPE="Release"

# Colors for output
RED='\033[0;31m'
GREEN='\033[0;32m'
YELLOW='\033[1;33m'
BLUE='\033[0;34m'
NC='\033[0m' # No Color

print_header() {
    echo -e "${BLUE}========================================${NC}"
    echo -e "${BLUE}  High-Performance C++ Matching Engine${NC}"
    echo -e "${BLUE}========================================${NC}"
}

print_status() {
    echo -e "${GREEN}[INFO]${NC} $1"
}

print_warning() {
    echo -e "${YELLOW}[WARNING]${NC} $1"
}

print_error() {
    echo -e "${RED}[ERROR]${NC} $1"
}

check_dependencies() {
    print_status "Checking build dependencies..."
    
    # Check for CMake
    if ! command -v cmake &> /dev/null; then
        print_error "CMake not found. Please install CMake 3.16 or later."
        exit 1
    fi
    
    # Check CMake version
    CMAKE_VERSION=$(cmake --version | head -n1 | cut -d' ' -f3)
    print_status "Found CMake version: $CMAKE_VERSION"
    
    # Check for C++ compiler
    if command -v g++ &> /dev/null; then
        GCC_VERSION=$(g++ --version | head -n1)
        print_status "Found GCC: $GCC_VERSION"
    elif command -v clang++ &> /dev/null; then
        CLANG_VERSION=$(clang++ --version | head -n1)
        print_status "Found Clang: $CLANG_VERSION"
    else
        print_error "No C++ compiler found. Please install GCC or Clang."
        exit 1
    fi
    
    # Check for make
    if ! command -v make &> /dev/null; then
        print_error "Make not found. Please install build tools."
        exit 1
    fi
}

clean_build() {
    print_status "Cleaning build directory..."
    if [ -d "$BUILD_DIR" ]; then
        rm -rf "$BUILD_DIR"
        print_status "Build directory cleaned."
    else
        print_status "Build directory doesn't exist, nothing to clean."
    fi
}

configure_cmake() {
    print_status "Configuring CMake with build type: $BUILD_TYPE"
    
    mkdir -p "$BUILD_DIR"
    cd "$BUILD_DIR"
    
    # Add optimizations for release builds
    if [ "$BUILD_TYPE" = "Release" ]; then
        print_status "Enabled optimizations for release build"
        cmake .. -DCMAKE_BUILD_TYPE=$BUILD_TYPE -DCMAKE_CXX_FLAGS="-O3 -march=native"
    else
        cmake .. -DCMAKE_BUILD_TYPE=$BUILD_TYPE
    fi
    
    print_status "CMake configuration completed."
}

build_project() {
    print_status "Building project..."
    
    cd "$BUILD_DIR"
    
    # Determine number of parallel jobs
    if command -v nproc &> /dev/null; then
        JOBS=$(nproc)
    elif [ "$(uname)" = "Darwin" ]; then
        JOBS=$(sysctl -n hw.ncpu)
    else
        JOBS=4
    fi
    
    print_status "Building with $JOBS parallel jobs..."
    make -j$JOBS
    
    print_status "Build completed successfully!"
}

run_tests() {
    print_status "Running tests..."
    
    cd "$BUILD_DIR"
    
    if [ -f "./matching_engine_tests" ]; then
        ./matching_engine_tests
        print_status "All tests passed!"
    else
        print_warning "Test executable not found. Build may have failed."
        return 1
    fi
}

run_benchmarks() {
    print_status "Running benchmarks..."
    
    cd "$BUILD_DIR"
    
    if [ -f "./matching_engine_benchmarks" ]; then
        ./matching_engine_benchmarks
        print_status "Benchmarks completed!"
    else
        print_warning "Benchmark executable not found. Build may have failed."
        return 1
    fi
}

run_demo() {
    print_status "Running demo..."
    
    cd "$BUILD_DIR"
    
    if [ -f "./matching_engine" ]; then
        ./matching_engine demo
    else
        print_warning "Main executable not found. Build may have failed."
        return 1
    fi
}

show_usage() {
    echo "Usage: $0 [command]"
    echo ""
    echo "Commands:"
    echo "  clean      - Clean build directory"
    echo "  debug      - Build in debug mode"
    echo "  release    - Build in release mode (default)"
    echo "  test       - Build and run tests"
    echo "  benchmark  - Build and run benchmarks"
    echo "  demo       - Build and run demo"
    echo "  all        - Clean, build, test, and run demo"
    echo ""
    echo "Examples:"
    echo "  $0              # Build in release mode"
    echo "  $0 debug        # Build in debug mode"
    echo "  $0 test         # Build and run tests"
    echo "  $0 clean        # Clean build directory"
}

main() {
    print_header
    
    case "${1:-release}" in
        "clean")
            clean_build
            ;;
        "debug")
            BUILD_TYPE="Debug"
            check_dependencies
            configure_cmake
            build_project
            ;;
        "release")
            BUILD_TYPE="Release"
            check_dependencies
            configure_cmake
            build_project
            ;;
        "test")
            BUILD_TYPE="Debug"  # Use debug for testing
            check_dependencies
            configure_cmake
            build_project
            run_tests
            ;;
        "benchmark")
            BUILD_TYPE="Release"  # Use release for benchmarks
            check_dependencies
            configure_cmake
            build_project
            run_benchmarks
            ;;
        "demo")
            BUILD_TYPE="Release"
            check_dependencies
            configure_cmake
            build_project
            run_demo
            ;;
        "all")
            clean_build
            BUILD_TYPE="Release"
            check_dependencies
            configure_cmake
            build_project
            BUILD_TYPE="Debug"
            configure_cmake
            build_project
            run_tests
            BUILD_TYPE="Release"
            configure_cmake
            build_project
            run_demo
            ;;
        "help"|"-h"|"--help")
            show_usage
            ;;
        *)
            print_error "Unknown command: $1"
            show_usage
            exit 1
            ;;
    esac
    
    print_status "Done!"
}

# Run main function with all arguments
main "$@"
