// A soft constraint that reads a member through a null handle is discarded with a warning, and the one
// of lower priority holds. That is decided at each call: with an object it is in force (18.5.13,
// 18.5.13.1; ruling of the request on null handles).
module t;
  class H;
    bit [3:0] v;
  endclass

  class C;
    rand bit [3:0] x;
    H h;
    constraint c { soft x == 2; soft x == h.v; }
  endclass

  C c;
  bit failed, wrong_null, wrong_object;

  function automatic void verdict(string what, bit ok);
    if (ok) $display("%s: ok", what);
    else $display("%s: wrong", what);
  endfunction

  initial begin
    c = new;
    repeat (20) begin
      if (c.randomize() != 1) failed = 1;
      if (c.x != 2) wrong_null = 1;
    end
    c.h = new;
    c.h.v = 7;
    repeat (20) begin
      if (c.randomize() != 1) failed = 1;
      if (c.x != 7) wrong_object = 1;
    end
    verdict("calls", !failed);
    verdict("null", !wrong_null);
    verdict("object", !wrong_object);
  end
endmodule
