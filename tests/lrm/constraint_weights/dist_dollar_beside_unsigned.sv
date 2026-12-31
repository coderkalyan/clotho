// An unsigned item does not change the order of a range with $. [-5:$] is -5 to 127 for a byte and
// has 133 values. The item 8'd200 is compared as unsigned and matches -56 (18.5.3, 11.4.13, 11.8.1).
module t;
  class C;
    rand byte s;
    constraint c { s dist {[-5:$] := 1, 8'd200 := 133}; }
  endclass

  C c;
  int negative, lower, upper, single;
  bit ok;

  // By the Hoeffding bound a count of 4000 calls is this far from its expected value with
  // probability below 5e-9.
  function automatic bit near(int n, int expected);
    return n > expected - 200 && n < expected + 200;
  endfunction

  // -5 to 60 are 66 values and 61 to 127 are 67. -5 to -1 have probability 5/266 together and are
  // missed with probability below 1e-32.
  initial begin
    c = new;
    ok = 1;
    repeat (4000) begin
      if (c.randomize() != 1) ok = 0;
      if (c.s > 60) upper++;
      else if (c.s >= -5) lower++;
      else if (c.s == -56) single++;
      else ok = 0;
      if (c.s >= -5 && c.s < 0) negative++;
    end
    if (!near(lower, 992) || !near(upper, 1008) || !near(single, 2000)) ok = 0;
    if (negative == 0) ok = 0;
    if (ok) $display("weights: ok");
    else $display("weights: wrong");
  end
endmodule
