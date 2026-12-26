// A random argument is solved before the other variables, so each of its values is equally
// probable, however many values it leaves for x (18.5.11).
module t;
  class C;
    rand bit [3:0] x;
    rand bit [1:0] y;
    function bit [3:0] same(bit [3:0] v);
      return v;
    endfunction
    constraint c { x <= same(y); }
  endclass

  C c;
  int count[4];
  bit ok;

  // Each value of y is expected 1000 times. By the Hoeffding bound the probability that any
  // count is outside 800 to 1200 is below 2e-8. If x and y were solved together, y would be 0
  // in 1 of 10 calls.
  initial begin
    c = new;
    ok = 1;
    repeat (4000) begin
      if (c.randomize() != 1) ok = 0;
      if (c.x > c.y) ok = 0;
      count[c.y]++;
    end
    foreach (count[i])
      if (count[i] < 800 || count[i] > 1200) ok = 0;
    if (ok) $display("uniform argument: ok");
    else $display("uniform argument: wrong");
  end
endmodule
