// In an inline block the later soft constraint has the higher priority. If it is impossible, the
// earlier one of the block holds, and both are above the class (18.5.13.1, 18.7).
module t;
  class C;
    rand bit [2:0] x, y;
    constraint c { x != 3; soft x == 1; soft y == 1; }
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
      if ((c.randomize() with { soft x == 2; soft x == 3; soft y == 2; soft y == 3; }) != 1) failed = 1;
      if (c.x != 2) wrong_x = 1;
      if (c.y != 3) wrong_y = 1;
    end
    verdict("calls", !failed);
    verdict("later impossible", !wrong_x);
    verdict("later possible", !wrong_y);
  end
endmodule
