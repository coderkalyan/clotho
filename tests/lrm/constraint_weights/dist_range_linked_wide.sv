// Within a range all solutions are equally probable, also if there are too many to list: about 2**63
// pairs here. The weight applies to the range as a whole (18.5.3), and 18.5.9 decides the rest.
module t;
  class C;
    rand bit [31:0] x, y;
    constraint c { x < y; x dist {[0:$] :/ 1}; }
  endclass

  C c;
  int both_low, both_high, apart;
  bit ok;

  // By the Hoeffding bound a count of 4000 calls is this far from its expected value with
  // probability below 5e-9.
  function automatic bit near(int n, int expected);
    return n > expected - 200 && n < expected + 200;
  endfunction

  // With each variable in the low or high half of its values, 1/4 of the pairs have both low, 1/4 both
  // high and 1/2 only y high. If the values of x were equally probable, both would be high in 1/2.
  initial begin
    c = new;
    ok = 1;
    repeat (4000) begin
      if (c.randomize() != 1 || c.x >= c.y) ok = 0;
      if (!c.y[31]) both_low++;
      else if (c.x[31]) both_high++;
      else apart++;
    end
    if (!near(both_low, 1000) || !near(both_high, 1000) || !near(apart, 2000)) ok = 0;
    if (ok) $display("solutions: ok");
    else $display("solutions: wrong");
  end
endmodule
