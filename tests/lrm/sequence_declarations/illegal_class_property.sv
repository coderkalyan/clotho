// 16.6: an expression shall not reference a non-static class property.
module top;
  class C;
    bit p;
  endclass

  bit clk;
  C h = new;

  cover property (@(posedge clk) h.p);
endmodule
