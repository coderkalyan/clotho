// A weight can be an expression of state variables, whose values are read in each call
// (18.5.3, 18.10).
module t;
  class C;
    rand bit x;
    int v, w;
    constraint c { x dist {0 := v, 1 := w + 1}; }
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
      if (h.x) count++;
    end
    if (ok && near(count, expected)) $display("%s: ok", name);
    else $display("%s: wrong", name);
  endfunction

  initial begin
    c = new;
    c.v = 1;
    c.w = 2;
    check("1 to 3", c, 3000);
    c.v = 3;
    c.w = 0;
    check("3 to 1", c, 1000);
  end
endmodule
