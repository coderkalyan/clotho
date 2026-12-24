// 16.6: a function in an expression shall not have a ref argument that is not const.
module top;
  bit clk;
  bit a;

  function automatic bit same(ref bit x);
    return x;
  endfunction

  cover property (@(posedge clk) same(a));
endmodule
