// An inline soft constraint on a variable that is not random in the call is discarded if it is
// false. The call does not fail, and a hard constraint in its place makes it fail (18.5.13, 18.11,
// 18.11.1; ruling: question 5 of soft-details).
module t;
  class C;
    rand bit [1:0] x, y;
  endclass

  C c;
  bit failed, wrong_x, wrong_y;

  function automatic void verdict(string what, bit ok);
    if (ok) $display("%s: ok", what);
    else $display("%s: wrong", what);
  endfunction

  initial begin
    c = new;
    c.y = 1;
    repeat (20) begin
      if ((c.randomize(x) with { soft x == 2; soft y == 3; }) != 1) failed = 1;
      if (c.x != 2) wrong_x = 1;
      if (c.y != 1) wrong_y = 1;
    end
    verdict("calls", !failed);
    verdict("argument", !wrong_x);
    verdict("other variable", !wrong_y);
    verdict("null, soft", (c.randomize(null) with { soft x == 1; }) == 1);
    verdict("null, hard", (c.randomize(null) with { x == 1; }) == 0);
  end
endmodule
