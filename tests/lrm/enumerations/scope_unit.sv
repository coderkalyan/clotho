// 6.19, 3.12.1: an enumeration in the compilation unit is visible in the modules that follow;
// a module's own name hides a member, which $unit:: still reaches.
typedef enum {red, green, blue} color_t;

module top;
  color_t c;
  int green = 50;
  initial begin
    c = blue;
    $display("%s %0d", c.name(), c);
    c = $unit::green;
    $display("%0d %0d", c, green);
  end
endmodule
