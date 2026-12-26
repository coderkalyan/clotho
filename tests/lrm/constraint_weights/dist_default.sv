// default stands for all values that are in no other item, and its weight is that of all of them
// together (18.5.3).
module t;
  class C;
    rand bit [2:0] x;
    constraint c { x dist {[0:1] :/ 3, default :/ 1}; }
  endclass

  C c;
  int count[8];
  int others;
  bit ok;

  // By the Hoeffding bound a count of 4000 calls is this far from its expected value with
  // probability below 5e-9.
  function automatic bit near(int n, int expected);
    return n > expected - 200 && n < expected + 200;
  endfunction

  // Each of the 6 other values has probability 1/24 and is missed with probability below 1e-73.
  initial begin
    c = new;
    ok = 1;
    repeat (4000) begin
      if (c.randomize() != 1) ok = 0;
      count[c.x]++;
    end
    foreach (count[i])
      if (i >= 2) begin
        others += count[i];
        if (count[i] == 0) ok = 0;
      end
    if (!near(count[0], 1500) || !near(count[1], 1500) || !near(others, 1000)) ok = 0;
    if (ok) $display("weights: ok");
    else $display("weights: wrong");
  end
endmodule
