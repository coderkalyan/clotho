// While the block of a dist is disabled, neither its set nor its weights have an effect
// (18.5.3, 18.9).
module t;
  class C;
    rand bit [1:0] x;
    constraint weights { x dist {0 := 1, 1 := 3}; }
  endclass

  C c;

  // An expected count of 0 is exact, because the value is excluded. By the Hoeffding bound another
  // count of 4000 calls is this far from its expected value with probability below 5e-9.
  function automatic bit near(int n, int expected);
    if (expected == 0) return n == 0;
    return n > expected - 200 && n < expected + 200;
  endfunction

  function automatic void check(string name, C h, int n0, int n1, int n2, int n3);
    int count[4];
    bit ok = 1;
    repeat (4000) begin
      if (h.randomize() != 1) ok = 0;
      count[h.x]++;
    end
    if (!near(count[0], n0) || !near(count[1], n1)) ok = 0;
    if (!near(count[2], n2) || !near(count[3], n3)) ok = 0;
    if (ok) $display("%s: ok", name);
    else $display("%s: wrong", name);
  endfunction

  initial begin
    c = new;
    check("enabled", c, 1000, 3000, 0, 0);
    c.weights.constraint_mode(0);
    check("disabled", c, 1000, 1000, 1000, 1000);
    c.weights.constraint_mode(1);
    check("enabled again", c, 1000, 3000, 0, 0);
  end
endmodule
