`timescale 1ns/1ns
// A clocking block may be declared in a checker.
module top;
  bit clk = 0;

  checker chk(logic clock);
    logic v = 0;
    clocking cb @(posedge clock);
      input v;
    endclocking
  endchecker

  chk c(clk);

  initial begin
    #10 clk = 1;
    #1 $display("done");
  end
endmodule
