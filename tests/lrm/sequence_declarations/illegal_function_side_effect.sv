// 16.6: a function in an expression shall have no side effects, even through another function.
module top;
  bit clk;
  bit a;
  int calls;

  function automatic void count();
    calls = calls + 1;
  endfunction

  function automatic bit same(bit x);
    count();
    return x;
  endfunction

  cover property (@(posedge clk) same(a));
endmodule
