// 16.5.2, example C3: a sequence used as a clock samples clk, so it sees the rise one fast tick late.
module top;
  bit clk, fastclk, a;

  sequence seq2;
    @(posedge fastclk) !clk ##1 clk;
  endsequence

  task fast_tick(bit vclk);
    #5 clk = vclk; fastclk = 1;
    #5 fastclk = 0;
  endtask

  cover property (@seq2 a) $display("%0d covered", $time);

  initial begin
    a = 1;
    fast_tick(0);
    fast_tick(1);  // clk rises at 15
    fast_tick(0);
    fast_tick(1);  // clk rises at 35
    fast_tick(0);
  end
endmodule
