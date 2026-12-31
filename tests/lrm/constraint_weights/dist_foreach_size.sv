// In a foreach the size of the array is a state variable that has the size chosen in the same
// call, also in a weight (18.5.3, 18.5.7.1).
module t;
  class C;
    rand bit a[];
    constraint sizes { a.size() inside {1, 7}; }
    constraint c { foreach (a[i]) a[i] dist {0 := 1, 1 := a.size()}; }
  endclass

  C c;
  int short_count, long_count, short_ones, long_ones;
  bit ok;

  // By the Hoeffding bound a count of 4000 calls is this far from its expected value with
  // probability below 5e-9.
  function automatic bit near(int n, int expected);
    return n > expected - 200 && n < expected + 200;
  endfunction

  // Each size has probability 1/2. The first element is then 1 in 1/2 or 7/8. With the size from
  // before the call it would be 1 in 11/16 for both.
  initial begin
    c = new;
    ok = 1;
    repeat (4000) begin
      if (c.randomize() != 1) ok = 0;
      if (c.a.size() == 1) begin
        short_count++;
        if (c.a[0]) short_ones++;
      end
      else if (c.a.size() == 7) begin
        long_count++;
        if (c.a[0]) long_ones++;
      end
      else ok = 0;
    end
    if (!near(short_count, 2000) || !near(long_count, 2000)) ok = 0;
    if (!near(short_ones, 1000) || !near(long_ones, 1750)) ok = 0;
    if (ok) $display("weights: ok");
    else $display("weights: wrong");
  end
endmodule
