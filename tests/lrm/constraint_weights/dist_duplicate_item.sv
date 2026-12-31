// The weights of a single value that is listed twice are added (18.5.3, the example with 101:/1
// twice).
module t;
  class C;
    rand bit [1:0] x;
    constraint c { x dist {0 :/ 1, 1 :/ 1, 1 :/ 1, 2 :/ 1}; }
  endclass

  C c;
  int count[4];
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
    if (!near(count[0], 1000) || !near(count[1], 2000) || !near(count[2], 1000)) ok = 0;
    if (count[3] != 0) ok = 0;
    if (ok) $display("weights: ok");
    else $display("weights: wrong");
  end
endmodule
