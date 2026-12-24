// 20.6.2, 6.24.3: a class is a bit-stream type made of its properties,
// inherited ones included.
class Base;
  bit [7:0] a;
endclass

class Derived extends Base;
  int  b;
  byte p[];
endclass

module top;
  Base    x;
  Derived y;
  initial begin
    x = new;
    y = new;
    $display("base %0d", $bits(x));
    $display("derived %0d", $bits(y));
    y.p = new[2];
    $display("derived, two bytes %0d", $bits(y));
  end
endmodule
