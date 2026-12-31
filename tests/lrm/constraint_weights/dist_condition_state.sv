// Only the dist in the selected branch has an effect if the condition is a state variable
// (18.5.3, 18.5.6, 18.5.12).
module t;
  class C;
    rand bit [1:0] x;
    bit m;
    constraint c {
      if (m) x dist {0 := 1, 1 := 3};
      else x dist {2 := 3, 3 := 1};
    }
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
    c.m = 1;
    check("if", c, 1000, 3000, 0, 0);
    c.m = 0;
    check("else", c, 0, 0, 3000, 1000);
  end
endmodule
