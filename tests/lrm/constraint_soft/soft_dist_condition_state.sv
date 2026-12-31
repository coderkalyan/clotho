// A soft dist can be a branch of an if-else. The state condition selects the one whose set and
// weights apply (18.5.13, 18.5.6, 18.5.3).
module t;
  class C;
    rand bit [1:0] x;
    bit m;
    constraint c {
      if (m) soft x dist {0 := 1, 1 := 3};
      else soft x dist {2 := 3, 3 := 1};
    }
  endclass

  C c;

  // By the Hoeffding bound a count of 4000 calls is this far from its expected value with
  // probability below 5e-9.
  function automatic bit near(int n, int expected);
    if (expected == 0) return n == 0;
    return n > expected - 200 && n < expected + 200;
  endfunction

  function automatic void show(bit m, int e0, int e1, int e2, int e3);
    int count[4];
    bit ok;
    ok = 1;
    c.m = m;
    repeat (4000) begin
      if (c.randomize() != 1) ok = 0;
      count[c.x]++;
    end
    if (!near(count[0], e0) || !near(count[1], e1)) ok = 0;
    if (!near(count[2], e2) || !near(count[3], e3)) ok = 0;
    if (ok) $display("m=%0d: ok", m);
    else $display("m=%0d: wrong", m);
  endfunction

  initial begin
    c = new;
    show(1, 1000, 3000, 0, 0);
    show(0, 0, 0, 3000, 1000);
  end
endmodule
