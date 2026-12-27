// Reads a document, changes it and prints it, in both ways TinyXML-2 can.
#include "tinyxml2.h"
#include <cstdio>
#include <cstring>
#include <string>
using namespace tinyxml2;

struct Names : XMLVisitor {
    std::string all;
    bool VisitEnter(const XMLElement& e, const XMLAttribute* a) override {
        all += e.Name();
        for (; a; a = a->Next()) all += std::string(" ") + a->Name() + "=" + a->Value();
        all += ";";
        return true;
    }
};

int main() {
    const char* text = "<?xml version=\"1.0\"?><!-- stock --><shop open=\"true\"><item id=\"1\" price=\"2.5\">Tea &amp; milk</item>"
                       "<item id=\"2\" price=\"10\"><![CDATA[a < b]]></item><empty/></shop>";
    XMLDocument doc;
    if (doc.Parse(text) != XML_SUCCESS) return 1;
    XMLElement* shop = doc.RootElement();
    double total = 0;
    for (XMLElement* e = shop->FirstChildElement("item"); e; e = e->NextSiblingElement("item")) total += e->DoubleAttribute("price");
    for (int i = 3; i < 40; ++i) {
        XMLElement* e = shop->InsertNewChildElement("item");
        e->SetAttribute("id", i);
        e->SetAttribute("price", i * 0.25);
        e->SetText(i % 2 ? "odd <one>" : "even");
    }
    shop->DeleteChild(shop->FirstChildElement("empty"));
    XMLPrinter pretty, compact(nullptr, true);
    doc.Print(&pretty), doc.Print(&compact);
    XMLDocument again;
    Names names;
    if (again.Parse(compact.CStr()) != XML_SUCCESS || !again.Accept(&names)) return 2;
    XMLDocument bad;
    bad.Parse("<a><b></a>");
    std::printf("%s%s\n%s\n%.2f %d %s\n", pretty.CStr(), compact.CStr(), names.all.c_str(), total, shop->ChildElementCount(), bad.ErrorName());
}
