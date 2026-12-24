// A local variable is not allowed in the argument of $sampled either.
module top;
  bit clk, go;
  int v;

  sequence s;
    int x;
    @(posedge clk) (go, x = v) ##1
      ($sampled(x) == v);
  endsequence

  cover property (s) $display("matched at %0d", $time);

  initial begin
    go = 1;
    v = 5;
    #10 clk = 1;
    #5 clk = 0;
    #5 clk = 1;
    #5;
  end
endmodule
