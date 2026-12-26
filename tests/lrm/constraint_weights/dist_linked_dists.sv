// The weights of two linked variables hold together if that is possible (18.5.3; request: ruling
// on two dist on linked variables).
module t;
  class C;
    rand bit x, y;
    constraint c {
      x || y;
      x dist {0 := 1, 1 := 3};
      y dist {0 := 1, 1 := 1};
    }
  endclass

  C c;
  int x_count, y_count;
  bit ok;

  // By the Hoeffding bound a count of 4000 calls is this far from its expected value with
  // probability below 5e-9.
  function automatic bit near(int n, int expected);
    return n > expected - 200 && n < expected + 200;
  endfunction

  // Both hold with probability 1/4 for {x, y} = 01, 1/2 for 10 and 1/4 for 11. The products of
  // the weights would give x=1 in 6/7; x before y would give y=1 in 5/8.
  initial begin
    c = new;
    ok = 1;
    repeat (4000) begin
      if (c.randomize() != 1) ok = 0;
      if (c.x) x_count++;
      if (c.y) y_count++;
    end
    if (!near(x_count, 3000) || !near(y_count, 2000)) ok = 0;
    if (ok) $display("weights: ok");
    else $display("weights: wrong");
  end
endmodule
