// default keeps its whole weight if another constraint excludes some of its values, like any
// other range (18.5.3).
module t;
  class C;
    rand bit [2:0] x;
    constraint c { x < 3; x dist {0 := 3, default :/ 1}; }
  endclass

  C c;
  int count[8];
  bit ok;

  // By the Hoeffding bound a count of 4000 calls is this far from its expected value with
  // probability below 5e-9.
  function automatic bit near(int n, int expected);
    return n > expected - 200 && n < expected + 200;
  endfunction

  // If each of the 7 values of default had weight 1/7, 0 would be expected 3652 times.
  initial begin
    c = new;
    ok = 1;
    repeat (4000) begin
      if (c.randomize() != 1) ok = 0;
      count[c.x]++;
    end
    if (!near(count[0], 3000) || !near(count[1], 500) || !near(count[2], 500)) ok = 0;
    foreach (count[i]) if (i >= 3 && count[i] != 0) ok = 0;
    if (ok) $display("weights: ok");
    else $display("weights: wrong");
  end
endmodule
