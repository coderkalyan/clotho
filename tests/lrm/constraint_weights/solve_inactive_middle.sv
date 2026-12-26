// An ordering with an inactive variable does not count, so a and d are not ordered through b
// while b is inactive (18.5.9, 18.8; request: ruling on orderings that count).
module t;
  class C;
    rand bit a, b;
    rand bit [1:0] d;
    constraint c { a -> d == 0; }
    constraint order { solve a before b; solve b before d; }
  endclass

  C c;

  // By the Hoeffding bound a count of 4000 calls is this far from its expected value with
  // probability below 5e-9.
  function automatic bit near(int n, int expected);
    return n > expected - 200 && n < expected + 200;
  endfunction

  function automatic void check(string name, C h, int expected);
    int count;
    bit ok = 1;
    repeat (4000) begin
      if (h.randomize() != 1) ok = 0;
      if (h.a) count++;
    end
    if (ok && near(count, expected)) $display("%s: ok", name);
    else $display("%s: wrong", name);
  endfunction

  initial begin
    c = new;
    check("b active", c, 2000);
    c.b.rand_mode(0);
    check("b inactive", c, 800);
  end
endmodule
