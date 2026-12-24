// An automatic variable cannot be a clocking signal.
module top;
  bit clk = 0;

  initial begin : blk
    automatic int s = 4;
    #10 s = 5;
    clk = 1;
  end

  clocking cb @(posedge clk);
    input v = blk.s;
  endclocking
endmodule
