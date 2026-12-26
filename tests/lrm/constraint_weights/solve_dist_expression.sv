// The weights of an expression hold if its variables are solved one after the other: a is uniform,
// and b is then chosen with the weights of a ^ b (18.5.3, 18.5.9).
module t;
  class C;
    rand bit a, b;
    constraint c { (a ^ b) dist {0 := 1, 1 := 3}; }
    constraint order { solve a before b; }
  endclass

  C c;
  int a_count, xor_count;
  bit ok;

  // By the Hoeffding bound a count of 4000 calls is this far from its expected value with
  // probability below 5e-9.
  function automatic bit near(int n, int expected);
    return n > expected - 200 && n < expected + 200;
  endfunction

  initial begin
    c = new;
    ok = 1;
    repeat (4000) begin
      if (c.randomize() != 1) ok = 0;
      if (c.a) a_count++;
      if (c.a != c.b) xor_count++;
    end
    if (!near(a_count, 2000) || !near(xor_count, 3000)) ok = 0;
    if (ok) $display("weights: ok");
    else $display("weights: wrong");
  end
endmodule
