// 13.4.1: the implicit variable has the return type, so an assignment to it
// truncates before the value is read back.
module top;
  int v = 300;

  function [7:0] f(int a);
    f = a;
    f = f / 2;
  endfunction

  initial $display("%0d", f(v));
endmodule
