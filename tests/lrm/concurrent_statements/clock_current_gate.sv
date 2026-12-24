// 16.5, 9.4.2.3: the clocking event uses current values, not sampled ones, and ticks only when
// clk changes, not when its iff condition does.
module top;
  bit clk, en, a;

  assert property (@(posedge clk iff en) a)
    $display("%0d pass", $time);
  else
    $display("%0d fail", $time);

  initial begin
    a = 1;
    #5 en = 1; clk = 1;  // a tick, though en is sampled as 0
    #5 clk = 0;
    #5 en = 0; clk = 1;  // no tick, though en is sampled as 1
    #2 en = 1;           // no tick, though clk is 1
    #3 clk = 0;
  end
endmodule
