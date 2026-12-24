// 16.5.2: a sequence as clock ticks at its end point, which rests on sampled values.
// clk rises with the edge of fclk at 15; the sequence sees it at the next one, 25.
module t;
  bit fclk, clk, low;
  sequence s;
    @(posedge fclk) !clk ##1 clk;
  endsequence
  a1: assert property (@s low) else $display("fail at %0d", $time);
  initial begin
    #5 fclk = 1;
    #5 fclk = 0;
    #5 fclk = 1; clk = 1;
    #5 fclk = 0;
    #5 fclk = 1;
    #5 fclk = 0;
    #5 fclk = 1;
    #5 $finish;
  end
endmodule
