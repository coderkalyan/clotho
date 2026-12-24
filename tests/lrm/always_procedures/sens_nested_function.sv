// 9.2.2.2.1: a function called by a called function is analyzed too.
module top;
  int a = 1, b = 2, y;

  function int inner();
    return b;
  endfunction

  function int outer(int x);
    return x + inner();
  endfunction

  always_comb y = outer(a);

  initial begin
    #1 b = 20;
    #1 $display("b changed: y=%0d", y);
  end
endmodule
