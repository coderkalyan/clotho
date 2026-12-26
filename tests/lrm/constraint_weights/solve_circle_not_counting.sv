// Orderings that would close a circle are no error while their block is disabled or while one of
// their variables is inactive, and the remaining ordering has its effect (18.5.9; request:
// ruling on orderings that count).
module t;
  class C;
    rand bit s, m;
    rand bit [1:0] d;
    constraint c { s -> d == 0; }
    constraint order { solve s before d; }
    constraint back { solve d before m; solve m before s; }
  endclass

  C c;

  // By the Hoeffding bound a count of 4000 calls is this far from its expected value with
  // probability below 5e-9.
  function automatic bit near(int n, int expected);
    return n > expected - 200 && n < expected + 200;
  endfunction

  function automatic void check(string name, C h);
    int count;
    bit ok = 1;
    repeat (4000) begin
      if (h.randomize() != 1) ok = 0;
      if (h.s) count++;
    end
    if (ok && near(count, 2000)) $display("%s: ok", name);
    else $display("%s: wrong", name);
  endfunction

  initial begin
    c = new;
    c.back.constraint_mode(0);
    check("disabled block", c);
    c.back.constraint_mode(1);
    c.m.rand_mode(0);
    check("inactive variable", c);
  end
endmodule
