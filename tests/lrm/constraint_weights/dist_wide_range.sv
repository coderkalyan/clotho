// The size of a range is not reduced to 64 bits: [0:$] has 2**64 values here, and its weight is
// 2**64 and not 0 (18.5.3).
module t;
  class C;
    rand bit [63:0] x;
    constraint c { x dist {[0:$] := 1, 5 := 64'hFFFF_FFFF_FFFF_FFFF}; }
  endclass

  C c;
  int five_count, high_count;
  bit ok;

  // By the Hoeffding bound a count of 4000 calls is this far from its expected value with
  // probability below 5e-9.
  function automatic bit near(int n, int expected);
    return n > expected - 200 && n < expected + 200;
  endfunction

  // A value of the range is below 2**32 with probability 2**-32.
  initial begin
    c = new;
    ok = 1;
    repeat (4000) begin
      if (c.randomize() != 1) ok = 0;
      if (c.x == 5) five_count++;
      if (c.x[63:32] != 0) high_count++;
    end
    if (!near(five_count, 2000) || !near(high_count, 2000)) ok = 0;
    if (ok) $display("weights: ok");
    else $display("weights: wrong");
  end
endmodule
