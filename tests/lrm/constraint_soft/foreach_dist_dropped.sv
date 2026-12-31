// If a hard constraint contradicts the soft dist of one iteration, only that one is discarded. Its
// weights have no effect, and those of the other elements stay (18.5.13, 18.5.3).
module t;
  class C;
    rand bit [1:0] a[3];
    constraint c {
      foreach (a[i]) soft a[i] dist {0 := 1, 1 := 3};
      a[1] > 1;
    }
  endclass

  C c;
  bit failed, outside;
  int ones_0, threes_1, ones_2;

  function automatic void verdict(string what, bit ok);
    if (ok) $display("%s: ok", what);
    else $display("%s: wrong", what);
  endfunction

  // By the Hoeffding bound a count of 4000 calls is this far from its expected value with
  // probability below 5e-9.
  function automatic bit near(int n, int expected);
    return n > expected - 200 && n < expected + 200;
  endfunction

  initial begin
    c = new;
    repeat (4000) begin
      if (c.randomize() != 1) failed = 1;
      if (c.a[0] > 1 || c.a[1] < 2 || c.a[2] > 1) outside = 1;
      if (c.a[0] == 1) ones_0++;
      if (c.a[1] == 3) threes_1++;
      if (c.a[2] == 1) ones_2++;
    end
    verdict("calls", !failed);
    verdict("values", !outside);
    verdict("weights of a[0]", near(ones_0, 3000));
    verdict("a[1] uniform", near(threes_1, 2000));
    verdict("weights of a[2]", near(ones_2, 3000));
  end
endmodule
