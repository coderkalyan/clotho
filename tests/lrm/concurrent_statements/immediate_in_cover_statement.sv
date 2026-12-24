// 16.14.3: the pass statement of a cover can be an immediate assertion.
module top;
  bit clk, a, b;

  cover property (@(posedge clk) a)
    assume (b) $display("%0d b", $time); else $display("%0d not b", $time);

  initial begin
    a = 1; b = 1;
    #5 clk = 1;
    #5 clk = 0;
  end
endmodule
