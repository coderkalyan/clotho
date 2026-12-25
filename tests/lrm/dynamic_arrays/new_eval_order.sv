// 7.5.1: the size operand is evaluated first, the initialization expression second.
module test;
  int m[2][];
  int d[];
  function int count();
    $display("size");
    return 2;
  endfunction
  function int pick();
    $display("init");
    return 1;
  endfunction
  initial begin
    m[1] = new[2];
    m[1][0] = 7;
    m[1][1] = 8;
    d = new[count()](m[pick()]);
    $display("%0d: %0d %0d", d.size(), d[0], d[1]);
  end
endmodule
