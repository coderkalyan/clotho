// The expression is compared with an unsigned item as unsigned, like by ==: 4'hF matches a signed
// variable of 4 bits that is -1 (18.5.3, 11.4.13, 11.8.1).
module t;
  class C;
    rand bit signed [3:0] s;
    constraint c { s dist {4'hF := 1, 3 := 1}; }
  endclass

  C c;
  int minus_one, three;
  bit ok;

  // By the Hoeffding bound a count of 4000 calls is this far from its expected value with
  // probability below 5e-9.
  function automatic bit near(int n, int expected);
    return n > expected - 200 && n < expected + 200;
  endfunction

  // If the numbers 15 and -1 were compared, s would always be 3.
  initial begin
    c = new;
    ok = 1;
    repeat (4000) begin
      if (c.randomize() != 1) ok = 0;
      if (c.s == -1) minus_one++;
      else if (c.s == 3) three++;
      else ok = 0;
    end
    if (!near(minus_one, 2000) || !near(three, 2000)) ok = 0;
    if (ok) $display("weights: ok");
    else $display("weights: wrong");
  end
endmodule
