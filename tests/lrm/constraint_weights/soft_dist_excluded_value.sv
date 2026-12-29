// A soft dist is not discarded if a hard constraint excludes one of its values: the others keep
// the ratio of their weights (18.5.13, 18.5.3; request: ruling on soft dist).
module t;
  class C;
    rand bit [1:0] x;
    constraint c { x != 2; soft x dist {1 := 1, 2 := 2, 3 := 5}; }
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
    if (count[0] != 0 || count[2] != 0) ok = 0;
    if (!near(count[1], 667) || !near(count[3], 3333)) ok = 0;
    if (ok) $display("weights: ok");
    else $display("weights: wrong");
  end
endmodule
