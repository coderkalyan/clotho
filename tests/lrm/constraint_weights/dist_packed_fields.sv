// dists on separate fields of one packed variable are independent of each other, so their weights
// hold exactly and nothing is reported (18.5.3).
module t;
  class C;
    rand bit [31:0] ctrl;
    constraint k {
      ctrl[3:0] dist {1 := 1, 2 := 3};
      ctrl[7:4] dist {4 := 1, 5 := 1};
    }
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
      if (c.randomize() != 1) failed = 1;
      count[2 * (c.ctrl[3:0] == 2) + (c.ctrl[7:4] == 5)]++;
    end
    if (failed) $display("a call failed");
    if (near(count[0], 500) && near(count[1], 500) && near(count[2], 1500) && near(count[3], 1500))
      $display("weights: ok");
    else $display("weights: %0d %0d %0d %0d", count[0], count[1], count[2], count[3]);
  end
endmodule
