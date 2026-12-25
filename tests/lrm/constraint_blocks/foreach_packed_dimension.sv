// foreach also iterates over packed dimensions, which follow the unpacked ones (18.5.7.1).
module t;
  class C;
    rand bit [1:0][7:0] p[2];
    constraint c { foreach (p[i, j]) p[i][j] == 16 * i + j + 1; }
  endclass

  C c;
  int ret;

  initial begin
    c = new;
    ret = c.randomize();
    $display("returned %0d: %h %h", ret, c.p[0], c.p[1]);
  end
endmodule
