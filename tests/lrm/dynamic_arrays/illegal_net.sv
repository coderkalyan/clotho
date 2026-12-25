// 6.7.1: an array of nets has a fixed size; only variables can be dynamic arrays.
module test;
  wire w[];
  logic d[];
  initial $display("%0d", d.size());
endmodule
