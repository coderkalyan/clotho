// A variable without an ordering is solved together with the last set, here u with c
// (18.5.9; request: ruling on variables without an ordering).
module t;
  class C;
    rand bit b, c;
    rand bit [1:0] u;
    constraint values { b -> u == 0; c -> u == 0; }
    constraint order { solve b before c; }
  endclass

  C c;
  int b_count, c_count;
  bit ok;

  // By the Hoeffding bound a count of 4000 calls is this far from its expected value with
  // probability below 5e-9.
  function automatic bit near(int n, int expected);
    return n > expected - 200 && n < expected + 200;
  endfunction

  // b is 1 in 1/2 of the calls; it would be 1/5 if u were solved with b. If b is 0, there are 5
  // values of {c, u} and c is 1 in one of them; it would be 1/2 if u were solved after c.
  initial begin
    c = new;
    ok = 1;
    repeat (4000) begin
      if (c.randomize() != 1) ok = 0;
      if (c.b) b_count++;
      if (!c.b && c.c) c_count++;
    end
    if (!near(b_count, 2000) || !near(c_count, 400)) ok = 0;
    if (ok) $display("order: ok");
    else $display("order: wrong");
  end
endmodule
