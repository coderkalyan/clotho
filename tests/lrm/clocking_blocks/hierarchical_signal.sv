`timescale 1ns/1ns
// An input may be a signal of another scope, here of an instance that follows the block.
module child;
  int state = 7;
endmodule

module top;
  bit clk = 0;
  int data = 1;

  clocking cb @(posedge clk);
    input data, status = u.state;
  endclocking

  child u();

  initial #10 begin
    data = 2;
    u.state = 8;
    clk = 1;
  end

  initial @(cb) $display("data %0d, status %0d", cb.data, cb.status);
endmodule
