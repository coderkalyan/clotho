// Each loop variable of foreach iterates over its own dimension (18.5.7.1).
module t;
  class C;
    rand bit [7:0] m[2][3];
    constraint c { foreach (m[i, j]) m[i][j] == 10 * i + j; }
  endclass

  C c;
  int ret;

  initial begin
    c = new;
    ret = c.randomize();
    $display("returned %0d", ret);
    foreach (c.m[i, j]) $display("m[%0d][%0d]=%0d", i, j, c.m[i][j]);
  end
endmodule
