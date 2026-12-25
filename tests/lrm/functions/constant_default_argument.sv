// 13.4.3: a constant function may have a default argument value that is a constant
// expression.
module top;
  localparam int K = 4;

  function int f(int a = K + 1);
    return a * 2;
  endfunction

  localparam int P = f();

  initial $display("%0d", P);
endmodule
