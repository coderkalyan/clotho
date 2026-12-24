// Strings are compared in full. The string changes before ticks 1 and 2 and not before
// tick 3.
module top;
  bit clk;
  int n = 1;
  string text;

  cover property (@(posedge clk) $changed(text))
    $display("tick %0d: changed", n);

  task tick();
    #5 clk = 1;
    #5 clk = 0;
    n = n + 1;
  endtask

  initial begin
    text = "cd";
    tick();
    text = "cde";
    tick();
    tick();
  end
endmodule
