// 10.8, 13.4.1: the expression of a return is evaluated as if assigned to the
// return type, here 16 bits wide; by itself the product has 8 bits.
module top;
  function [15:0] f(input [7:0] x, y);
    return x * y;
  endfunction

  initial $display("%0d", f(8'd200, 8'd200));
endmodule
