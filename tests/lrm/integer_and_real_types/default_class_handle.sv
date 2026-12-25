// 6.8 Table 6-7: a class variable starts as null.
module top;
  class Box;
    int v;
  endclass
  Box b;
  initial $display("null %b", b == null);
endmodule
