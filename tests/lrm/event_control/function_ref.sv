// 13.4: no function with a ref argument in an event expression.
module top;
  int v = 0, w = 0;

  function automatic int tens(ref int x, input int y);
    return (x + y) / 10;
  endfunction

  always @(tens(v, w)) $display("change at %0d", $time);

  initial #1 v = 12;
endmodule
