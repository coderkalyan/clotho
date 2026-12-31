// $ is the lowest or highest value of the type that the expression has by itself, also if the items
// widen it: -2 or 1 for the sum of two signed 2-bit variables. [$:-1] and [0:$] have 2 values each
// (18.5.3, 11.4.13).
module t;
  class Low;
    rand bit signed [1:0] a, b;
    constraint c { a + b dist {[$:-1] := 1, 1 := 2}; }
  endclass

  class High;
    rand bit signed [1:0] a, b;
    constraint c { a + b dist {[0:$] := 1, -2 := 2}; }
  endclass

  Low l;
  High h;
  int l_count[-4:2], h_count[-4:2];
  bit failed;

  // By the Hoeffding bound a count of 4000 calls is this far from its expected value with
  // probability below 5e-9.
  function automatic bit near(int n, int expected);
    return n > expected - 200 && n < expected + 200;
  endfunction

  // The full sums are -4 to 2. If $ were the limit of int, 1 and -2 would practically never occur.
  initial begin
    l = new;
    h = new;
    repeat (4000) begin
      if (l.randomize() != 1) failed = 1;
      l_count[int'(l.a) + int'(l.b)]++;
      if (h.randomize() != 1) failed = 1;
      h_count[int'(h.a) + int'(h.b)]++;
    end
    if (failed) $display("a call failed");
    if (near(l_count[1], 2000) && l_count[-2] + l_count[-1] + l_count[1] == 4000)
      $display("[$:-1]: ok");
    else $display("[$:-1]: wrong");
    if (near(h_count[-2], 2000) && h_count[-2] + h_count[0] + h_count[1] == 4000)
      $display("[0:$]: ok");
    else $display("[0:$]: wrong");
  end
endmodule
