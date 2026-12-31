// An inline disable soft discards the soft constraints of the class and those before it in the
// block, not those after it. A disable soft in the class does not reach the block (18.5.13.2,
// 18.5.13.1, 18.7).
module t;
  class C;
    rand bit [1:0] x, y;
    constraint c { soft x == 2; disable soft y; }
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
      if ((c.randomize() with { soft x != 0; disable soft x; soft x != 3; soft y == 2; }) != 1) failed = 1;
      seen_x[c.x] = 1;
      if (c.y != 2) wrong_y = 1;
    end
    verdict("calls", !failed);
    verdict("inline", seen_x == 4'b0111);
    verdict("class", !wrong_y);
  end
endmodule
