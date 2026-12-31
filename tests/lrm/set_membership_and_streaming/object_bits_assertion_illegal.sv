// Ruling on 16.6: a concurrent assertion cannot refer to class properties, so it cannot take the bits of an object.
module top;
  class C;
    byte a = 1;
  endclass
  C h = new;
  bit clk;
  assert property (@(posedge clk) byte'(h) == 1);
endmodule
