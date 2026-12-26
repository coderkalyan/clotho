// In a foreach a later iteration has the higher priority. A descending dimension is iterated from
// its left bound, so the last iteration is index 0 (18.5.13.1, 18.5.7.1).
module t;
  class C;
    rand bit [3:0] x, y;
    bit up[0:2];
    bit down[2:0];
    constraint c {
      foreach (up[i]) soft x == i;
      foreach (down[i]) soft y == i;
    }
  endclass

  C c;
  int ret;

  initial begin
    c = new;
    ret = c.randomize();
    $display("returned %0d ascending %0d descending %0d", ret, c.x, c.y);
  end
endmodule
