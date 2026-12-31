// disable soft on an element discards its soft dist with set and weights, so the element is uniform.
// The other element keeps its weights (18.5.13.2, 18.5.13, 18.5.3).
module t;
  class C;
    rand bit [1:0] a[2];
    constraint c {
      foreach (a[i]) soft a[i] dist {0 := 1, 1 := 9};
      disable soft a[0];
    }
  endclass

  C c;
  bit failed, outside;
  int count_0[4];
  int ones_1;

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
      count_0[c.a[0]]++;
      if (c.a[1] > 1) outside = 1;
      if (c.a[1] == 1) ones_1++;
    end
    verdict("calls", !failed);
    verdict("a[0] uniform", near(count_0[0], 1000) && near(count_0[1], 1000)
                            && near(count_0[2], 1000) && near(count_0[3], 1000));
    verdict("a[1] values", !outside);
    verdict("a[1] weights", near(ones_1, 3600));
  end
endmodule
