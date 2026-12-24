// Reals are compared as reals: 1.25 and 1.375 differ, though both round to 1. The value
// changes before ticks 1 and 2 and not before tick 3.
module top;
  bit clk;
  int n = 1;
  real number;

  cover property (@(posedge clk) $changed(number))
    $display("tick %0d: changed", n);

  task tick();
    #5 clk = 1;
    #5 clk = 0;
    n = n + 1;
  endtask

  initial begin
    number = 1.25;
    tick();
    number = 1.375;
    tick();
    tick();
  end
endmodule
