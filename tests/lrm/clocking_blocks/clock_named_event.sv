`timescale 1ns/1ns
// The clocking event may be a named event, written without parentheses.
module top;
  event ev;
  int v = 1;

  clocking cb @ev;
    input v;
  endclocking

  initial begin
    #10 v = 2; ->ev;
    #10 v = 3; ->ev;
  end

  initial repeat (2) @(cb) $display("at %0d: %0d", $time, cb.v);
endmodule
