#pragma once
#include <string>
namespace desktop {
void eval(const std::string&);
void action(const std::string&, const std::string&);
void tick();
void message(std::string);
void init(int argc, char** argv);
}
