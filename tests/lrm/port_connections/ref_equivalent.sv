// 23.3.3.2, 6.22.2: a ref port accepts an equivalent type, which need not match.
// Neither range is that of the port's type (6.22.1 e), f), and bits correspond by
// significance.
module child(ref logic [0:3] r, ref int i);
  initial begin
    #1 r[0] = 1'b1;
    i = -2;
  end
endmodule

module top;
  logic [3:0] v = 4'b0000;
  bit signed [0:31] b;
  child c(v, b);

  initial #2 $display("%b %0d", v, b);
endmodule
