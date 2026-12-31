// The size of a range is taken from its bounds in their common type. 8'd5 and -1 are 5 and 2**32-1 in
// 32 unsigned bits, so the size is 2**32-5. Each bound is compared with s by itself: s >= 8'd5 is
// unsigned and s <= -1 is signed, so the range matches all negative values (18.5.3, 11.4.13, 11.8.1).
module t;
  class C;
    rand bit signed [7:0] s;
    constraint c { s dist {[8'd5:-1] := 1, 1 := 32'hFFFF_FFFB}; }
  endclass

  C c;
  int lower, upper, one;
  bit ok;

  // By the Hoeffding bound a count of 4000 calls is this far from its expected value with
  // probability below 5e-9.
  function automatic bit near(int n, int expected);
    return n > expected - 200 && n < expected + 200;
  endfunction

  // If the size were 0, 128 (the values that match) or 251 (in 8 bits), s would practically always
  // be 1.
  initial begin
    c = new;
    ok = 1;
    repeat (4000) begin
      if (c.randomize() != 1) ok = 0;
      if (c.s == 1) one++;
      else if (c.s < -64) lower++;
      else if (c.s < 0) upper++;
      else ok = 0;
    end
    if (!near(one, 2000) || !near(lower, 1000) || !near(upper, 1000)) ok = 0;
    if (ok) $display("weights: ok");
    else $display("weights: wrong");
  end
endmodule
