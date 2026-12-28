// i takes the indices of the first dimension (1, 0) and j those of the second
// (3, 4, 5).
module top;
  class C;
    rand bit [2:0] a[1:0][3:5];
    constraint c { foreach (a[i, j]) a[i][j] == 3 * i + j - 3; }
  endclass

  C c;
  int ok;

  initial begin
    c = new;
    ok = c.randomize();
    $display("ok=%0d", ok);
    $display("a[0][3:5]=%0d %0d %0d", c.a[0][3], c.a[0][4], c.a[0][5]);
    $display("a[1][3:5]=%0d %0d %0d", c.a[1][3], c.a[1][4], c.a[1][5]);
  end
endmodule
