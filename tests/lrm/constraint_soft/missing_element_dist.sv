// A missing element in the list of a soft dist discards the whole soft dist, with a warning. Its other
// value has no effect (18.5.13; ruling of the request on missing elements).
module t;
  class C;
    rand bit [3:0] x;
    bit [3:0] m[3];
    int k;
    constraint c { soft x == 2; soft x dist {m[k] := 1, 3 := 1}; }
  endclass

  C c;
  bit failed, wrong;

  function automatic void verdict(string what, bit ok);
    if (ok) $display("%s: ok", what);
    else $display("%s: wrong", what);
  endfunction

  initial begin
    c = new;
    c.m = '{5, 6, 7};
    c.k = 3;
    repeat (20) begin
      if (c.randomize() != 1) failed = 1;
      if (c.x != 2) wrong = 1;
    end
    verdict("calls", !failed);
    verdict("x", !wrong);
  end
endmodule
