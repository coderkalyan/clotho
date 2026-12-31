// disable soft leaves the condition in front of the soft constraint that it discards: p -> soft q
// becomes p -> 1. A null handle in that condition still makes the call fail (18.5.13.2, the example
// with c_1; 18.5.12).
module t;
  class H;
    int v;
  endclass

  class C;
    rand bit [3:0] x;
    H h;
    constraint c {
      if (h.v == 1) soft x == 1;
      disable soft x;
    }
  endclass

  C c;
  bit succeeded, changed;

  function automatic void verdict(string what, bit ok);
    if (ok) $display("%s: ok", what);
    else $display("%s: wrong", what);
  endfunction

  initial begin
    c = new;
    c.x = 9;
    repeat (20) begin
      if (c.randomize() != 0) succeeded = 1;
      if (c.x != 9) changed = 1;
    end
    verdict("calls fail", !succeeded);
    verdict("x unchanged", !changed);
  end
endmodule
