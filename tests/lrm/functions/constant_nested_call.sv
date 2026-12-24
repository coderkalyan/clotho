// 13.4.3: a constant function may call another constant function, and a system
// function that is allowed in constant expressions.
module top;
  function int g(int a);
    return a + 1;
  endfunction

  function int f();
    return g(3) * 10 + $clog2(17);
  endfunction

  localparam int P = f();

  initial $display("%0d", P);
endmodule
