// 6.24.3, 20.6.2, 20.9: a static property belongs to no object, so it is no part of an object's
// bits in a cast, $bits or a bit counting function.
module top;
  class C;
    static real r = 5;
    static byte s = 5;
    byte b = 6;
  endclass

  C c = new;
  byte y;

  initial begin
    y = byte'(c);
    $display("%h %0d %0d", y, $bits(c), $countones(c));
  end
endmodule
