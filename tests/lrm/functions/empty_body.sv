// 13.4: a function without statements returns the current value of its implicit
// variable, here never assigned.
module top;
  function [3:0] f();
  endfunction

  initial $display("%b", f());
endmodule
