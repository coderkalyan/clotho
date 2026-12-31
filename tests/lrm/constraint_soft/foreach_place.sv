// A foreach has the priority of its place in the block: above the soft constraints before it, below
// those after it (18.5.13.1).
module t;
  class C;
    rand bit [3:0] x, y;
    bit m[3];
    constraint c {
      soft x == 1;
      foreach (m[i]) {
        soft x == 5 + i;
        soft y == 5 + i;
      }
      soft y == 1;
    }
  endclass

  C c;
  bit failed, wrong_x, wrong_y;

  function automatic void verdict(string what, bit ok);
    if (ok) $display("%s: ok", what);
    else $display("%s: wrong", what);
  endfunction

  initial begin
    c = new;
    repeat (20) begin
      if (c.randomize() != 1) failed = 1;
      if (c.x != 7) wrong_x = 1;
      if (c.y != 1) wrong_y = 1;
    end
    verdict("calls", !failed);
    verdict("before the foreach", !wrong_x);
    verdict("after the foreach", !wrong_y);
  end
endmodule
