// A tick at time 0 records the default sampled value, not the one assigned at time 0.
module top;
  bit clk;
  int v = 1;

  cover property (@(posedge clk) $past(v) == 1) $display("%0d: holds", $time);

  initial begin
    v = 2;
    #0 clk = 1;
    #2 clk = 0;
    #3 clk = 1;
    #5;
  end
endmodule
