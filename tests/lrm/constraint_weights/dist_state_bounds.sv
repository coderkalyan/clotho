// A bound of a range can be a state variable. Its value in each call determines the values of the
// range and its weight (18.5.3).
module t;
  class C;
    rand bit [1:0] x;
    int hi;
    constraint c { x dist {0 := 3, [1:hi] := 1}; }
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
    c.hi = 1;
    check("1 value", c, 3000, 1000, 0, 0);
    c.hi = 3;
    check("3 values", c, 2000, 667, 667, 667);
  end
endmodule
