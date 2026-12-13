#include "Enhanced/PresetDatabase.h"
#include <cassert>
#include <cstdio>
int main(int argc,char** argv) {
 assert(argc==2); std::string path=argv[1];
 { PresetDatabase db(path); db.save("a' OR 1=1 --","first"); db.save("other","second"); db.save("other","updated"); assert(db.load("other")=="updated"); assert(!db.load("missing")); try {db.save("","x"); assert(false);} catch(const std::invalid_argument&) {} }
 { PresetDatabase db(path); assert(db.load("a' OR 1=1 --")=="first"); assert(db.remove("other")); assert(!db.remove("other")); assert(!db.load("other")); }
 std::puts("Database tests passed");
}
