// Orderings from several blocks form a chain, whatever the order of the blocks: a is solved
// first, then b, then d (18.5.9).
module t;
  class C;
    rand bit a, b;
    rand bit [1:0] d;
    constraint c { a -> b == 0; b -> d == 0; }
    constraint second { solve b before d; }
    constraint first { solve a before b; }
  endclass

  C c;
  int a_count, b_count;
  bit ok;

  // By the Hoeffding bound a count of 4000 calls is this far from its expected value with
  // probability below 5e-9.
  function automatic bit near(int n, int expected);
    return n > expected - 200 && n < expected + 200;
  endfunction

  // a is 1 in 1/2 of the calls. b is 1 in 1/2 of the calls where a is 0. If b were solved
  // together with d, that would be 1/5; if a were solved together with b, a would be 1 in 1/3.
  initial begin
    c = new;
    ok = 1;
    repeat (4000) begin
      if (c.randomize() != 1) ok = 0;
      if (c.a) a_count++;
      if (c.b) b_count++;
    end
    if (!near(a_count, 2000) || !near(b_count, 1000)) ok = 0;
    if (ok) $display("order: ok");
    else $display("order: wrong");
  end
endmodule
