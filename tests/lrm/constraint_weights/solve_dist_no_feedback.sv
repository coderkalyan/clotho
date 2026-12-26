// The weights of a variable that is solved later do not change the choice of the earlier one: s is
// 0 or 1 equally often although s=1 needs the value of d with the small weight (18.5.9).
module t;
  class C;
    rand bit s, d;
    constraint c { s -> d == 0; d dist {0 := 1, 1 := 7}; }
    constraint order { solve s before d; }
  endclass

  C c;
  int count;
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
      if (c.s) count++;
    end
    if (!near(count, 2000)) ok = 0;
    if (ok) $display("order: ok");
    else $display("order: wrong");
  end
endmodule
