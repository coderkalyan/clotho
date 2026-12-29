// A soft dist under a random condition limits x to its set only where the condition is true, and
// there its weights apply (18.5.13.1, 18.5.5, 18.5.3; question 2 of dist-joint-weights).
module t;
  class C;
    rand bit g;
    rand bit [1:0] x;
    constraint c { g -> soft x dist {0 := 1, 1 := 3}; }
  endclass

  C c;
  bit seen[2][4];
  int count[4];
  int calls, trues;
  bit failed;

  // By the Hoeffding bound a count of 4000 calls is this far from its expected value with
  // probability below 5e-9.
  function automatic bit near(int n, int expected);
    return n > expected - 200 && n < expected + 200;
  endfunction

  // g is 1 in a third of the calls, so about 12000 calls give the 4000 that are counted.
  initial begin
    c = new;
    while (trues < 4000 && calls < 40000) begin
      calls++;
      if (c.randomize() == 1) begin
        seen[c.g][c.x] = 1;
        if (c.g) begin
          trues++;
          count[c.x]++;
        end
      end
      else failed = 1;
    end
    if (failed) $display("a call failed");
    foreach (seen[i, j]) if (seen[i][j]) $display("g=%0d x=%0d", i, j);
    if (near(count[0], 1000) && near(count[1], 3000)) $display("weights: ok");
    else $display("weights: wrong");
  end
endmodule
