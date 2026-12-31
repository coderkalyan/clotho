// The weights of a dist in the constraint block of a call hold (18.5.3, 18.7).
module t;
  class C;
    rand bit [1:0] x;
  endclass

  C c;
  int count[4];
  bit failed;

  // By the Hoeffding bound a count of 4000 calls is this far from its expected value with
  // probability below 5e-9.
  function automatic bit near(int n, int expected);
    return n > expected - 200 && n < expected + 200;
  endfunction

  initial begin
    c = new;
    repeat (4000) begin
      if (c.randomize() with { x dist {0 := 1, 1 := 3}; } != 1) failed = 1;
      count[c.x]++;
    end
    if (failed) $display("a call failed");
    if (near(count[0], 1000) && near(count[1], 3000) && count[2] == 0 && count[3] == 0)
      $display("weights: ok");
    else $display("weights: %0d %0d %0d %0d", count[0], count[1], count[2], count[3]);
  end
endmodule
