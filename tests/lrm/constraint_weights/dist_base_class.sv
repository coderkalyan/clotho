// A derived class inherits a dist of its base class with its weights (18.5.3, 18.5.2).
module t;
  class Base;
    rand bit x;
    constraint c { x dist {0 := 1, 1 := 3}; }
  endclass

  class Derived extends Base;
    rand bit y;
  endclass

  Derived d;
  int count[2];
  bit ok;

  // By the Hoeffding bound a count of 4000 calls is this far from its expected value with
  // probability below 5e-9.
  function automatic bit near(int n, int expected);
    return n > expected - 200 && n < expected + 200;
  endfunction

  initial begin
    d = new;
    ok = 1;
    repeat (4000) begin
      if (d.randomize() != 1) ok = 0;
      count[d.x]++;
    end
    if (!near(count[0], 1000) || !near(count[1], 3000)) ok = 0;
    if (ok) $display("weights: ok");
    else $display("weights: wrong");
  end
endmodule
