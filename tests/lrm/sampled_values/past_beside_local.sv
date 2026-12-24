// A sampled value function of a static variable may be compared with a local one.
module top;
  bit clk, go;
  int v;

  sequence s;
    int x;
    @(posedge clk) (go, x = v) ##1
      ($past(v) == x);
  endsequence

  cover property (s) $display("matched at %0d", $time);

  initial begin
    go = 1;
    v = 5;
    #10 clk = 1;
    #5 clk = 0;
    go = 0;
    v = 6;
    #5 clk = 1;
    #5;
  end
endmodule
