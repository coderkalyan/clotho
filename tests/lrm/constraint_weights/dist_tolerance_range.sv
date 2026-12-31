// An item can be a tolerance range: [5 +/- 1] is [4:6], and := gives its weight to each of the 3
// values (18.5.3, 11.4.13).
module t;
  class C;
    rand bit [3:0] x;
    constraint c { x dist {[5 +/- 1] := 1, 0 := 3}; }
  endclass

  C c;
  int count[16];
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
    if (!near(count[4], 667) || !near(count[5], 667) || !near(count[6], 667)) ok = 0;
    if (!near(count[0], 2000)) ok = 0;
    if (count[0] + count[4] + count[5] + count[6] != 4000) ok = 0;
    if (ok) $display("weights: ok");
    else $display("weights: wrong");
  end
endmodule
