// 16.17: expect is a procedural statement, not a module item like assert property.
module top;
  bit clk, a;

  expect (@(posedge clk) a) $display("%0d pass", $time); else $display("%0d fail", $time);

  initial begin
    a = 1;
    #5 clk = 1;
    #5 clk = 0;
  end
endmodule
