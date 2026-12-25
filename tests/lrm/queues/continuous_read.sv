// 6.21: a reference to an element of a queue is limited to procedural blocks.
module top;
  int q[$] = {1, 2};
  int y;

  assign y = q[0];

  initial #1 $display("done");
endmodule
