// A comma or right parenthesis inside matched (), {} or "" does not end an
// actual argument (22.5.1).
`define INTS(x, y) $display("%0d %0d", x, y)
`define TEXTS(x, y) $display(x, y)
module t;
  function int add(int x, int y);
    return x + y;
  endfunction
  initial begin
    `INTS(add(1, 2), 3);
    `INTS({2'd1, 2'd2}, 4);
    `TEXTS("a,b)", "(c");
  end
endmodule
