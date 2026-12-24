// 9.2.3: a final procedure allows only what a function allows, so no expect.
module top;
  bit clk, a;

  final expect (@(posedge clk) a) $display("%0d pass", $time); else $display("%0d fail", $time);

  initial begin
    a = 1;
    #5 clk = 1;
    #5 clk = 0;
  end
endmodule
