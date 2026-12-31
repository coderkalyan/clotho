// $ is the lowest value in the order in which the expression is compared with the other bound. A
// signed variable is compared with 8'd5 as unsigned, so [$:8'd5] is 0 to 5 (18.5.3, 11.4.13, 11.8.1).
module t;
  class C;
    rand bit signed [7:0] s;
    constraint c { s dist {[$:8'd5] := 1, 7 := 6}; }
  endclass

  C c;
  int count[6];
  int seven;
  bit ok;

  // By the Hoeffding bound a count of 4000 calls is this far from its expected value with
  // probability below 5e-9.
  function automatic bit near(int n, int expected);
    return n > expected - 200 && n < expected + 200;
  endfunction

  // If $ were -128, the range would be empty or contain the negative values too.
  initial begin
    c = new;
    ok = 1;
    repeat (4000) begin
      if (c.randomize() != 1) ok = 0;
      if (c.s >= 0 && c.s <= 5) count[c.s]++;
      else if (c.s == 7) seven++;
      else ok = 0;
    end
    foreach (count[i]) if (!near(count[i], 333)) ok = 0;
    if (!near(seven, 2000)) ok = 0;
    if (ok) $display("weights: ok");
    else $display("weights: wrong");
  end
endmodule
