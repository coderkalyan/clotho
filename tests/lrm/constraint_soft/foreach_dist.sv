// A soft dist in a foreach gives each element its own weights, which can use the loop variable
// (18.5.13, 18.5.3, 18.5.7.1).
module t;
  class C;
    rand bit [1:0] a[2];
    constraint c { foreach (a[i]) soft a[i] dist {0 := 1 + 2 * i, 1 := 3 - 2 * i}; }
  endclass

  C c;
  bit failed, outside;
  int ones_0, ones_1;

  function automatic void verdict(string what, bit ok);
    if (ok) $display("%s: ok", what);
    else $display("%s: wrong", what);
  endfunction

  // By the Hoeffding bound a count of 4000 calls is this far from its expected value with
  // probability below 5e-9.
  function automatic bit near(int n, int expected);
    return n > expected - 200 && n < expected + 200;
  endfunction

  // The weights of 0 and 1 are 1:3 for a[0] and 3:1 for a[1].
  initial begin
    c = new;
    repeat (4000) begin
      if (c.randomize() != 1) failed = 1;
      if (c.a[0] > 1 || c.a[1] > 1) outside = 1;
      if (c.a[0] == 1) ones_0++;
      if (c.a[1] == 1) ones_1++;
    end
    verdict("calls", !failed);
    verdict("values", !outside);
    verdict("weights of a[0]", near(ones_0, 3000));
    verdict("weights of a[1]", near(ones_1, 1000));
  end
endmodule
