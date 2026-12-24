// 20.11: any scope can be named, here one block of a loop generate.
module top;
  bit clk;

  for (genvar i = 0; i < 2; i++) begin : g
    bit ran;
    a1: assert property (@(posedge clk) 1'b1) ran = 1;
  end

  initial begin
    $assertoff(0, top.g[0]);
    #5 clk = 1;
    #5 $display("g[0] %0d, g[1] %0d", g[0].ran, g[1].ran);
  end
endmodule
