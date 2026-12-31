// In soft h.v == 0 -> x == 1 the null handle is inside the soft constraint, which is discarded with a
// warning. The call succeeds, and h.v is not read as 0, which would make x 1 (18.5.13; ruling of the
// request on null handles).
module t;
  class H;
    int v;
  endclass

  class C;
    rand bit [3:0] x;
    H h;
    constraint c { soft x == 2; soft h.v == 0 -> x == 1; }
  endclass

  C c;
  bit failed, wrong;

  function automatic void verdict(string what, bit ok);
    if (ok) $display("%s: ok", what);
    else $display("%s: wrong", what);
  endfunction

  initial begin
    c = new;
    repeat (20) begin
      if (c.randomize() != 1) failed = 1;
      if (c.x != 2) wrong = 1;
    end
    verdict("calls", !failed);
    verdict("x", !wrong);
  end
endmodule
