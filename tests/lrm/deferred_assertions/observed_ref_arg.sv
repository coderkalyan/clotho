// 16.4: an input argument has the value from the assertion; a ref argument uses and
// assigns the variable itself when the subroutine runs.
module top;
  int x;
  function automatic void report(input int v, ref int r);
    $display("input=%0d ref=%0d", v, r);
    r = 9;
  endfunction
  initial begin
    #1 x = 1;
    a1: assert #0 (0) else report(x, x);
    x = 5;
    #1 $display("x=%0d", x);
    $finish;
  end
endmodule
