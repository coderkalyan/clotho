// The items of a dist on a real variable can be single real values, also with := (18.5.3).
module t;
  class C;
    rand real r;
    constraint c { r dist {1.5 := 1, 2.5 := 3}; }
  endclass

  C c;
  int low_count, high_count;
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
      if (c.r == 1.5) low_count++;
      else if (c.r == 2.5) high_count++;
      else ok = 0;
    end
    if (!near(low_count, 1000) || !near(high_count, 3000)) ok = 0;
    if (ok) $display("weights: ok");
    else $display("weights: wrong");
  end
endmodule
