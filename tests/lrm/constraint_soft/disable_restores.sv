// Soft constraints that disable soft discards contradict nothing any more. y == 1 has the lowest
// priority and would be discarded for the other two, but holds without them (18.5.13.2, 18.5.13).
module t;
  class C;
    rand bit [1:0] x, y;
    constraint c {
      soft y == 1;
      soft y == x;
      soft x == 2;
      disable soft x;
    }
  endclass

  C c;
  bit failed, wrong_y;
  bit [3:0] seen_x;

  function automatic void verdict(string what, bit ok);
    if (ok) $display("%s: ok", what);
    else $display("%s: wrong", what);
  endfunction

  initial begin
    c = new;
    repeat (500) begin
      if (c.randomize() != 1) failed = 1;
      if (c.y != 1) wrong_y = 1;
      seen_x[c.x] = 1;
    end
    verdict("calls", !failed);
    verdict("y", !wrong_y);
    verdict("x", seen_x == 4'b1111);
  end
endmodule
