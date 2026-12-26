// A derived class can order inherited variables, named with super and this (18.5.9:
// implicit_class_handle in constraint_primary).
module t;
  class B;
    rand bit s;
    rand bit [1:0] d;
    constraint c { s -> d == 0; }
  endclass

  class D extends B;
    constraint order { solve super.s before this.d; }
  endclass

  D c;
  int count;
  bit ok;

  // By the Hoeffding bound a count of 4000 calls is this far from its expected value with
  // probability below 5e-9.
  function automatic bit near(int n, int expected);
    return n > expected - 200 && n < expected + 200;
  endfunction

  // s is 1 in 1/2 of the calls; without the ordering in 1/5.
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
