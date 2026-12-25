// 16.12.11: always takes a range, not a single index as nexttime does.
module top;
  bit clk, a;
  assert property (@(posedge clk) always [2] a);
  initial begin
    #5 clk = 1;
    #5 $finish;
  end
endmodule
