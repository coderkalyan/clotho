// The weights of a value in two ranges are added after each range has kept its whole weight for
// the values that another constraint leaves (18.5.3, the examples with x > 101 and with 101).
module t;
  class C;
    rand bit [2:0] x;
    constraint c { x > 2; x dist {[0:3] :/ 4, [3:4] := 1}; }
  endclass

  C c;
  int count[8];
  bit ok;

  // By the Hoeffding bound a count of 6000 calls is this far from its expected value with
  // probability below 5e-9.
  function automatic bit near(int n, int expected);
    return n > expected - 250 && n < expected + 250;
  endfunction

  // 3 gets the 4 of the first range and 1 of the second. If the first range gave 1 to each of its
  // values, 3 would be expected 4000 times.
  initial begin
    c = new;
    ok = 1;
    repeat (6000) begin
      if (c.randomize() != 1) ok = 0;
      count[c.x]++;
    end
    if (!near(count[3], 5000) || !near(count[4], 1000)) ok = 0;
    if (count[3] + count[4] != 6000) ok = 0;
    if (ok) $display("weights: ok");
    else $display("weights: wrong");
  end
endmodule
