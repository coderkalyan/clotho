// Two iterations each put a soft dist on the same variable, and their sets have no common value. The
// set and the weights of the later iteration hold (18.5.13.1, 18.5.3).
module t;
  class C;
    rand bit [1:0] x;
    bit m[2];
    constraint c { foreach (m[i]) soft x dist {2 * i := 1, 2 * i + 1 := 3}; }
  endclass

  C c;
  bit failed, outside;
  int threes;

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
      if (c.x < 2) outside = 1;
      if (c.x == 3) threes++;
    end
    verdict("calls", !failed);
    verdict("values", !outside);
    verdict("weights", near(threes, 3000));
  end
endmodule
