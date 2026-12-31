// If x is inactive, a random weight of its value only has to be nonzero. The size of the weight
// does not change how often it is chosen (18.5.3, 18.5.9, 18.8).
module t;
  class C;
    rand bit [1:0] w;
    rand bit x;
    constraint c { x dist {0 := w, 1 := 1}; }
  endclass

  C c;
  int count[4];
  bit ok;

  // By the Hoeffding bound a count of 4000 calls is this far from its expected value with
  // probability below 5e-9.
  function automatic bit near(int n, int expected);
    return n > expected - 200 && n < expected + 200;
  endfunction

  // If w were chosen in proportion to its value, 1, 2 and 3 would be expected 667, 1333 and 2000
  // times.
  initial begin
    c = new;
    c.x.rand_mode(0);
    c.x = 0;
    ok = 1;
    repeat (4000) begin
      if (c.randomize() != 1) ok = 0;
      count[c.w]++;
    end
    if (count[0] != 0 || c.x != 0) ok = 0;
    for (int i = 1; i < 4; i++) if (!near(count[i], 1333)) ok = 0;
    if (ok) $display("w: ok");
    else $display("w: wrong");
  end
endmodule
