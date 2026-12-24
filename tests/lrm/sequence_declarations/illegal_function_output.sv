// 16.6: a function in an expression shall not have an output argument.
module top;
  bit clk;
  bit a, b;

  function automatic bit same(bit x, output bit y);
    y = x;
    return x;
  endfunction

  cover property (@(posedge clk) same(a, b));
endmodule
