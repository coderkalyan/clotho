// 16.14.3: the pass statement of a cover shall not include a concurrent assume.
module top;
  bit clk, a, b;

  cover property (@(posedge clk) a)
    assume property (@(posedge clk) b) $display("%0d b", $time); else $display("%0d not b", $time);

  initial begin
    a = 1; b = 1;
    #5 clk = 1;
    #5 clk = 0;
  end
endmodule
