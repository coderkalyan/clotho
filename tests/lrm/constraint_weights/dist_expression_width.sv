// The expression and an item are sized like the operands of ==. The items have 32 bits, so the sum
// of two 4-bit variables is not truncated and can be 16 (18.5.3, 11.4.13, 11.8.2).
module t;
  class C;
    rand bit [3:0] a, b;
    constraint c { a + b dist {16 := 1, 1 := 1}; }
  endclass

  C c;
  int one, sixteen, total;
  bit ok;

  // By the Hoeffding bound a count of 4000 calls is this far from its expected value with
  // probability below 5e-9.
  function automatic bit near(int n, int expected);
    return n > expected - 200 && n < expected + 200;
  endfunction

  // With a sum of 4 bits, 16 would match nothing and the full sum would be 1 or 17.
  initial begin
    c = new;
    ok = 1;
    repeat (4000) begin
      if (c.randomize() != 1) ok = 0;
      total = int'(c.a) + int'(c.b);
      if (total == 1) one++;
      else if (total == 16) sixteen++;
      else ok = 0;
    end
    if (!near(one, 2000) || !near(sixteen, 2000)) ok = 0;
    if (ok) $display("weights: ok");
    else $display("weights: wrong");
  end
endmodule
