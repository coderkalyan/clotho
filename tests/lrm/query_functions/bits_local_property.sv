// Ruling on 20.6.2 and 6.24.3: $bits counts local and protected members, also those of an object inside.
class Inner;
  local byte s = 1;
  byte       t = 2;
endclass
class Outer;
  protected int x = 3;
  Inner         i = new;
endclass

module top;
  Outer o;
  initial begin
    o = new;
    $display("%0d", $bits(o));
  end
endmodule
