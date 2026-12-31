// A bound of a range can be a random variable. The size of the range, and with it the weight,
// follows from the value that the variable gets in the same call (18.5.3, 18.5.9).
module t;
  class C;
    rand bit [1:0] hi, x;
    constraint c { x dist {0 := 1, [1:hi] := 2}; }
  endclass

  C c;
  int count[4][4];
  bit ok;

  // By the Hoeffding bound a count of 10000 calls is this far from its expected value with
  // probability below 5e-9.
  function automatic bit near(int n, int expected);
    return n > expected - 317 && n < expected + 317;
  endfunction

  // The 10 combinations with x <= hi are legal, so hi has a value in (hi+1)/10. The weights then
  // are 1 for 0 and 2 for each of the hi values of the range.
  initial begin
    c = new;
    ok = 1;
    repeat (10000) begin
      if (c.randomize() != 1) ok = 0;
      count[c.hi][c.x]++;
    end
    foreach (count[i, j])
      if (j > i) begin
        if (count[i][j] != 0) ok = 0;
      end
      else if (!near(count[i][j], 1000 * (i + 1) * (j == 0 ? 1 : 2) / (2 * i + 1))) ok = 0;
    if (ok) $display("weights: ok");
    else $display("weights: wrong");
  end
endmodule
