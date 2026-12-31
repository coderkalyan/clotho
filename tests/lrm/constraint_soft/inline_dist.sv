// An inline soft dist whose set has no value in common with a soft dist of the class discards that
// one, and its own weights hold (18.5.13, 18.5.13.1, 18.5.3, 18.7).
module t;
  class C;
    rand bit [1:0] x;
    constraint c { soft x dist {0 := 1, 1 := 1}; }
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
      if ((c.randomize() with { soft x dist {2 := 1, 3 := 3}; }) != 1) failed = 1;
      if (c.x < 2) outside = 1;
      if (c.x == 3) threes++;
    end
    verdict("calls", !failed);
    verdict("values", !outside);
    verdict("weights", near(threes, 3000));
  end
endmodule
