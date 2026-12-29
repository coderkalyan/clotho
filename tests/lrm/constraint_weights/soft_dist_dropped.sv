// A soft dist is discarded if only values outside its set or of weight 0 are left. Its weights
// then have no effect (18.5.13, 18.5.3; request: ruling on soft dist).
module t;
  class C;
    rand bit [1:0] x;
    constraint c { x > 1; soft x dist {0 := 1, 1 := 3, 2 := 0}; }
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
    if (!near(count[2], 2000) || !near(count[3], 2000)) ok = 0;
    if (ok) $display("uniform: ok");
    else $display("uniform: wrong");
  end
endmodule
