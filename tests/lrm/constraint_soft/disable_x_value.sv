// `disable soft` reads no value of its operand, so an operand that holds x and is not randomized in
// the call discards the soft constraints that reference it, and the call succeeds (18.5.13.2).
module t;
  class C;
    rand logic [3:0] x;
    rand logic [1:0] a[2];
    rand bit [3:0] y;
    constraint block { soft x == 3; disable soft x; soft y == 7; }
    constraint loops { foreach (a[i]) soft a[i] == i; }
    constraint other { foreach (a[i]) disable soft a[i]; }
  endclass
  class D;
    rand logic [3:0] x;
    rand bit [3:0] y;
    constraint c { soft x == 3; soft y == 7; }
  endclass

  initial begin
    C c = new;
    D d = new;
    int ok;
    ok = c.randomize(y);
    $display("%0d %0d", ok, c.y);
    ok = d.randomize(y) with { disable soft x; };
    $display("%0d %0d", ok, d.y);
  end
endmodule
