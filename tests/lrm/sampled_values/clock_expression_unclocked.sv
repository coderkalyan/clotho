// In the clock expression of an assertion the clock of a value change function
// shall be explicit, even with a default clocking.
module top;
  bit clk, en;
  bit go = 1;

  default clocking cb @(posedge clk);
  endclocking

  cover property (@(posedge clk iff $rose(en)) go)
    $display("tick at %0d", $time);

  initial begin
    #10 clk = 1;
    #5 clk = 0;
    en = 1;
    #5 clk = 1;
    #5;
  end
endmodule
