// A range whose low bound is above its high bound contains no values, so its weight does not
// matter (18.5.3, 11.4.13).
module t;
  class C;
    rand bit [1:0] x;
    int lo = 3, hi = 1;
    constraint c { x dist {[lo:hi] :/ 3, 0 := 1, 2 := 1}; }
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
    if (!near(count[0], 2000) || !near(count[2], 2000)) ok = 0;
    if (count[1] != 0 || count[3] != 0) ok = 0;
    if (ok) $display("weights: ok");
    else $display("weights: wrong");
  end
endmodule
