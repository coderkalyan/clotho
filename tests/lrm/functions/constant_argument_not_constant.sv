// 13.4.3: the arguments of a constant function call shall be constant expressions.
module top;
  int v = 3;

  function int f(int a);
    return a;
  endfunction

  localparam int P = f(v);

  initial $display("done");
endmodule
