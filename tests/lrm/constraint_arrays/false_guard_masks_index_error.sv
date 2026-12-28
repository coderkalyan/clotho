// A false state guard removes the constraint together with the error of its
// index: past the end, x, or read through a null handle. No constraint is left,
// and all elements are still randomized.
module top;
  class PastEnd;
    rand bit [1:0] a[2];
    int k = 2;
    constraint c { k < 2 -> a[k] == 1; }
  endclass

  class Unknown;
    rand bit [1:0] a[2];
    bit on = 0;
    logic [1:0] k = 2'b0x;
    constraint c { on -> a[k] == 1; }
  endclass

  class Cfg;
    int k;
  endclass

  class NullHandle;
    rand bit [1:0] a[2];
    Cfg h;
    constraint c { h != null -> a[h.k] == 1; }
  endclass

  PastEnd p;
  Unknown u;
  NullHandle n;
  bit [15:0] seen_p, seen_u, seen_n;  // indexed by {a[0], a[1]}
  int fails_p, fails_u, fails_n;

  initial begin
    p = new;
    u = new;
    n = new;
    repeat (600) begin
      if (p.randomize() != 1) fails_p++;
      if (u.randomize() != 1) fails_u++;
      if (n.randomize() != 1) fails_n++;
      seen_p[{p.a[0], p.a[1]}] = 1;
      seen_u[{u.a[0], u.a[1]}] = 1;
      seen_n[{n.a[0], n.a[1]}] = 1;
    end
    $display("past the end: fails=%0d seen=%b", fails_p, seen_p);
    $display("unknown: fails=%0d seen=%b", fails_u, seen_u);
    $display("null handle: fails=%0d seen=%b", fails_n, seen_n);
  end
endmodule
