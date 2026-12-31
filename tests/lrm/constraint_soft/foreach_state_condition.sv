// A state condition in a foreach decides at each call which iterations have a soft constraint. The
// last of those prevails (18.5.13.1, 18.5.7.1, 18.5.12).
module t;
  class C;
    rand bit [3:0] x;
    bit enabled[3];
    constraint c { foreach (enabled[i]) if (enabled[i]) soft x == i + 1; }
  endclass

  C c;

  function automatic void verdict(string what, bit ok);
    if (ok) $display("%s: ok", what);
    else $display("%s: wrong", what);
  endfunction

  function automatic void check(string what, bit [3:0] expected);
    bit ok = 1;
    repeat (20) if (c.randomize() != 1 || c.x != expected) ok = 0;
    verdict(what, ok);
  endfunction

  initial begin
    c = new;
    c.enabled = '{1, 1, 1};
    check("all", 3);
    c.enabled = '{1, 1, 0};
    check("first two", 2);
    c.enabled = '{1, 0, 0};
    check("first", 1);
    c.enabled = '{0, 1, 1};
    check("last two", 3);
  end
endmodule
