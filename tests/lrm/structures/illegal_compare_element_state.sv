// 11.2.2, 6.22.2: one 4-state member makes a packed structure 4-state, so it is
// not equivalent to a 2-state vector and arrays of the two cannot be compared.
module t;
  struct packed { bit a; logic b; } x [2];
  bit [1:0] y [2];
  initial $display("%b", x == y);
endmodule
