// 13.4: a function with a const ref argument may be called in a continuous
// assignment, which follows the variable referred to.
module top;
  int v = 3;
  wire [31:0] w;

  function automatic int f(const ref int a);
    return a * 2;
  endfunction

  assign w = f(v);

  initial begin
    #1 $display("%0d", w);
    v = 4;
    #1 $display("%0d", w);
  end
endmodule
