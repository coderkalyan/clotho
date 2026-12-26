// default covers all values of the type of the expression, also the negative ones (18.5.3).
module t;
  class C;
    rand bit signed [2:0] x;
    constraint c { x dist {[0:3] :/ 1, default :/ 1}; }
  endclass

  C c;
  int count[-4:3];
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
      count[c.x]++;
    end
    foreach (count[i]) if (!near(count[i], 500)) ok = 0;
    if (ok) $display("weights: ok");
    else $display("weights: wrong");
  end
endmodule
