// mini_main.cpp - standalone main() for the mini test framework
#include "mini_test.hpp"

int main(int argc, char** argv) {
  return ::mini::Runner::instance().run(argc, argv);
}
