// 16.17: expect can be the statement of an initial procedure.
module top;
  bit clk, a;

  initial expect (@(posedge clk) a) $display("%0d pass", $time); else $display("%0d fail", $time);

  initial begin
    a = 1;
    #5 clk = 1;
    #5 clk = 0;
  end
endmodule
