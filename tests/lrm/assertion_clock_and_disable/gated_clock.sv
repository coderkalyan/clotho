// 16.5.2, 9.4.2.3: "clk iff en" uses en as it is when clk changes; a change of en alone is no tick.
// en rises just before the edge at 5, falls just before the one at 15, rises at 17 while clk is 1,
// and falls by NBA after the edge at 25.
module t;
  bit clk, en, low;
  a1: assert property (@(posedge clk iff en) low) else $display("fail at %0d", $time);
  initial begin
    #5 en = 1; clk = 1;
    #5 clk = 0;
    #5 en = 0; clk = 1;
    #2 en = 1;
    #3 clk = 0;
    #5 clk = 1; en <= 0;
    #5 $finish;
  end
endmodule
