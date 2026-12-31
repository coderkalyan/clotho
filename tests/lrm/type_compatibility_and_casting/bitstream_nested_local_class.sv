// Ruling on 6.24.3: the definition of a bit-stream type is recursive, so an object inside the source may have no local
// members either.
module top;
  class Inner;
    local byte s = 1;
    byte t = 2;
  endclass
  class Outer;
    byte x = 3;
    Inner i = new;
  endclass
  typedef bit [23:0] bits_t;
  Outer o = new;
  initial begin
    $display("%h", bits_t'(o));
  end
endmodule
