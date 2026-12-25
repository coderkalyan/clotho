// 20.6.2, 6.24.1: a packed union has the size of its largest member, not the sum.
module top;
  union packed {
    logic [7:0]      a;
    bit   [1:0][3:0] b;
  } u;
  initial $display("%0d", $bits(u));
endmodule
