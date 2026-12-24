// An array port and its connection must have as many unpacked dimensions. A
// packed dimension of the same size does not stand in for one.
module child(input var logic [1:0] p[2]);
endmodule

module top;
  logic a[2][2];
  child c(a);
endmodule
