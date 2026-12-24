// 3.12.1: a compilation-unit item is not accessible by a hierarchical reference.
int v = 1;

module top;
  initial $display("v %0d", $root.v);
endmodule
