// 13.4: a function with a const ref argument may be called in a procedural
// continuous assignment, which is reevaluated when the argument changes.
module top;
  int v = 1;
  int x;

  function automatic int f(const ref int a);
    return a * 10;
  endfunction

  initial begin
    assign x = f(v);
    #1 $display("%0d", x);
    v = 2;
    #1 $display("%0d", x);
  end
endmodule
