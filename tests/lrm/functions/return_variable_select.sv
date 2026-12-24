// 13.4.1: the function name is a variable inside the function: parts of it can
// be written and read.
module top;
  function [7:0] f(input [3:0] a);
    f[7:4] = a;
    f[3:0] = ~f[7:4];
  endfunction

  initial $display("%b", f(4'b1010));
endmodule
