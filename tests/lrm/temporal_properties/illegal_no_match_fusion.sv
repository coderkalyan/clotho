// 16.12.22 a: an empty sequence does not fuse with another (16.9.2.1), so this
// one has no match and is degenerate.
module top;
  bit clk, a, b;
  assert property (@(posedge clk) a[*0] ##0 b);
  initial begin
    #5 clk = 1;
    #5 $finish;
  end
endmodule
