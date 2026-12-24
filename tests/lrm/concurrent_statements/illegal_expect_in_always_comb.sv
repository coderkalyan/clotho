// 9.2.2.2.2: an always_comb shall not include a statement that blocks, such as expect.
module top;
  bit clk, a;

  always_comb expect (@(posedge clk) a) $display("%0d pass", $time); else $display("%0d fail", $time);

  initial begin
    a = 1;
    #5 clk = 1;
    #5 clk = 0;
  end
endmodule
