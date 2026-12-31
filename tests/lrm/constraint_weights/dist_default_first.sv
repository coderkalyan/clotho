// default leaves out the values of all other items, also of those that follow it (18.5.3).
module t;
  class C;
    rand bit [1:0] x;
    constraint c { x dist {default :/ 3, 0 := 1}; }
  endclass

  C c;
  int count[4];
  bit ok;

  // By the Hoeffding bound a count of 4000 calls is this far from its expected value with
  // probability below 5e-9.
  function automatic bit near(int n, int expected);
    return n > expected - 200 && n < expected + 200;
  endfunction

  // If default contained 0, 0 would be expected 1750 times.
  initial begin
    c = new;
    ok = 1;
    repeat (4000) begin
      if (c.randomize() != 1) ok = 0;
      count[c.x]++;
    end
    foreach (count[i]) if (!near(count[i], 1000)) ok = 0;
    if (ok) $display("weights: ok");
    else $display("weights: wrong");
  end
endmodule
