// With two loop variables the right one changes faster, and a descending dimension runs down from
// its left bound. The last iteration that is not excluded has the highest priority (18.5.13.1,
// 18.5.7.1, 12.7.3).
module t;
  class C;
    rand bit [3:0] x, y;
    bit up[2][3];
    bit down[1:0][2:0];
    constraint c {
      foreach (up[i, j]) if (!(i == 1 && j == 2)) soft x == 3 * i + j;
      foreach (down[i, j]) if (!(i == 0 && j == 0)) soft y == 3 * i + j;
    }
  endclass

  C c;
  bit failed, wrong_x, wrong_y;

  function automatic void verdict(string what, bit ok);
    if (ok) $display("%s: ok", what);
    else $display("%s: wrong", what);
  endfunction

  // The last iterations are (1, 1) for x and (0, 1) for y.
  initial begin
    c = new;
    repeat (20) begin
      if (c.randomize() != 1) failed = 1;
      if (c.x != 4) wrong_x = 1;
      if (c.y != 1) wrong_y = 1;
    end
    verdict("calls", !failed);
    verdict("ascending", !wrong_x);
    verdict("descending", !wrong_y);
  end
endmodule
