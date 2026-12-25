// 6.21: an element of a dynamically sized array variable, such as a queue, shall
// not be written by a continuous assignment.
module top;
  int q[$];
  int v = 3;

  assign q[0] = v;

  initial #1 $display("%0d", v);
endmodule
