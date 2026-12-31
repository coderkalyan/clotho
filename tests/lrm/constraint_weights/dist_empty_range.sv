// A range whose low bound is above its high bound contains no values, so its weight does not
// matter. With := its size is 0 and not hi - lo + 1, which is -1 here (18.5.3, 11.4.13).
module t;
  class C;
    rand bit [1:0] x, y;
    int lo = 3, hi = 1;
    constraint c {
      x dist {[lo:hi] :/ 3, 0 := 1, 2 := 1};
      y dist {[lo:hi] := 3, 0 := 1, 2 := 1};
    }
  endclass

  C c;
  int x_count[4], y_count[4];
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
      x_count[c.x]++;
      y_count[c.y]++;
    end
    if (failed) $display("a call failed");
    if (near(x_count[0], 2000) && near(x_count[2], 2000) && x_count[0] + x_count[2] == 4000)
      $display(":/ ok");
    else $display(":/ wrong");
    if (near(y_count[0], 2000) && near(y_count[2], 2000) && y_count[0] + y_count[2] == 4000)
      $display(":= ok");
    else $display(":= wrong");
  end
endmodule
