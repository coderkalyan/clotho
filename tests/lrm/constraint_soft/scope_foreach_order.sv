// In std::randomize() with, a foreach has the priority of its place, and its last iteration is the
// highest one in it (18.5.13.1, 18.12.1).
module t;
  bit m[3];
  bit [3:0] x, y;
  int ret;
  bit failed, wrong_x, wrong_y;

  function automatic void verdict(string what, bit ok);
    if (ok) $display("%s: ok", what);
    else $display("%s: wrong", what);
  endfunction

  initial begin
    repeat (20) begin
      ret = std::randomize(x, y) with {
        soft x == 9;
        foreach (m[i]) {
          soft x == i;
          soft y == i;
        }
        soft y == 9;
      };
      if (ret != 1) failed = 1;
      if (x != 2) wrong_x = 1;
      if (y != 9) wrong_y = 1;
    end
    verdict("calls", !failed);
    verdict("before the foreach", !wrong_x);
    verdict("after the foreach", !wrong_y);
  end
endmodule
