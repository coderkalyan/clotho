// A soft constraint is not discarded for the weights of a hard dist: it removes the value of the
// largest weight, and the others keep their ratio (18.5.13, 18.5.3).
module t;
  class C;
    rand bit [1:0] x;
    constraint c { x dist {0 := 1, 1 := 3, 2 := 4}; soft x < 2; }
  endclass

  C c;
  int count[4];
  bit ok;

  // By the Hoeffding bound a count of 4000 calls is this far from its expected value with
  // probability below 5e-9.
  function automatic bit near(int n, int expected);
    return n > expected - 200 && n < expected + 200;
  endfunction

  initial begin
    c = new;
    ok = 1;
    repeat (4000) begin
      if (c.randomize() != 1) ok = 0;
      count[c.x]++;
    end
    if (count[2] != 0 || count[3] != 0) ok = 0;
    if (!near(count[0], 1000) || !near(count[1], 3000)) ok = 0;
    if (ok) $display("weights: ok");
    else $display("weights: wrong");
  end
endmodule
