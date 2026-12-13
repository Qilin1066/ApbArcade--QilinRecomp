#include "capture_options.hpp"
#include <cstdio>
int main() {
    using namespace qilin::tools;
    unsigned failed = 0;
    const auto check = [&](bool ok, const char* value) { if (!ok) { ++failed; std::fprintf(stderr,"FAIL %s\n",value); } };
    for (const char* value : {"1junk:frame.png","1:","1:bad\nfile",":frame.png","-1:frame.png","18446744073709551616:frame.png"})
        check(!parse_frame_output(value),value);
    for (const char* value : {"crt:640junkx480","crt:640x480junk","none:0x480","none:640x0","crt:640xx480","crt:-1x480","wrong:640x480","none:16385x480","none:640x16385"})
        check(!parse_capture_look(value),value);
    const auto frame = parse_frame_output("0:C:\\captures\\frame.png");
    check(frame && frame->frame == 0 && frame->path == "C:\\captures\\frame.png","valid Windows destination");
    const auto largest = parse_capture_look("none:16384x16384");
    check(largest.has_value(),"maximum output dimensions");
    const auto look = parse_capture_look("crt:1080x1920");
    check(look && look->effect == qilin::gfx::Effect::crt && look->width == 384 && look->height == 512 && look->output_width == 1080 && look->output_height == 1920,"valid portrait CRT");
    return failed ? 1 : 0;
}
