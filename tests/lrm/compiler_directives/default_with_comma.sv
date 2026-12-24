// A default may contain a comma or right parenthesis inside matched parentheses or
// a string literal (22.5.1).
`define M(a=add(1, 2), b="c,d)") $display("%0d %s", a, b)
module t;
  function int add(int x, int y);
    return x + y;
  endfunction
  initial `M();
endmodule
