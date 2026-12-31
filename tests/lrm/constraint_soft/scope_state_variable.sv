// A variable that is not an argument of std::randomize() is a constant in a soft constraint too. A
// false soft constraint on it is discarded and does not change it (18.5.13, 18.12.1; ruling:
// question 5 of soft-details).
module t;
  bit [1:0] x, y;
  int ret;
  bit failed, wrong_x, wrong_y;

  function automatic void verdict(string what, bit ok);
    if (ok) $display("%s: ok", what);
    else $display("%s: wrong", what);
  endfunction

  initial begin
    y = 1;
    repeat (20) begin
      ret = std::randomize(x) with { soft x == y; soft y == 3; };
      if (ret != 1) failed = 1;
      if (x != 1) wrong_x = 1;
      if (y != 1) wrong_y = 1;
    end
    verdict("calls", !failed);
    verdict("argument", !wrong_x);
    verdict("other variable", !wrong_y);
  end
endmodule
