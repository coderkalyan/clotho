// A range of real values with :/ has its weight as a whole, next to a single real value. The values
// in the range are uniformly distributed (18.5.3, 18.4.1).
module t;
  class C;
    rand real r;
    constraint c { r dist {[1.0:2.0] :/ 1, 2.5 := 3}; }
  endclass

  C c;
  int range_count, lower_count, single_count;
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
      if (c.r >= 1.0 && c.r <= 2.0) range_count++;
      else if (c.r == 2.5) single_count++;
      else ok = 0;
      if (c.r < 1.5) lower_count++;
    end
    if (!near(range_count, 1000) || !near(lower_count, 500) || !near(single_count, 3000)) ok = 0;
    if (ok) $display("weights: ok");
    else $display("weights: wrong");
  end
endmodule
