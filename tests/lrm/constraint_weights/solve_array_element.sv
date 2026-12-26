// An ordering can name single elements of one array (18.5.9: a select in constraint_primary).
module t;
  class C;
    rand bit [1:0] a[2];
    constraint c { (a[0] == 3) -> (a[1] == 0); }
    constraint order { solve a[0] before a[1]; }
  endclass

  C c;
  int count;
  bit ok;

  // By the Hoeffding bound a count of 4000 calls is this far from its expected value with
  // probability below 5e-9.
  function automatic bit near(int n, int expected);
    return n > expected - 200 && n < expected + 200;
  endfunction

  // a[0] is 3 in 1/4 of the calls; without the ordering in 1/13.
  initial begin
    c = new;
    ok = 1;
    repeat (4000) begin
      if (c.randomize() != 1) ok = 0;
      if (c.a[0] == 3) count++;
    end
    if (!near(count, 1000)) ok = 0;
    if (ok) $display("order: ok");
    else $display("order: wrong");
  end
endmodule
