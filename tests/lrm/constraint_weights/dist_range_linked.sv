// Within a range all solutions are equally probable, and not all values of the expression: x=0
// leaves 3 values for y, x=1 leaves 2 and x=2 leaves 1. The weight applies to the range as a whole
// (18.5.3) and does not say how it is spread within the range, so 18.5.9 decides that.
module t;
  class C;
    rand bit [1:0] x, y;
    constraint c { x < y; x dist {[0:2] := 1}; }
  endclass

  C c;
  int count[4][4];
  bit ok;

  // By the Hoeffding bound a count of 6000 calls is this far from its expected value with
  // probability below 5e-9.
  function automatic bit near(int n, int expected);
    return n > expected - 250 && n < expected + 250;
  endfunction

  // If the values of x were equally probable, x=2 y=3 would be expected 2000 times.
  initial begin
    c = new;
    ok = 1;
    repeat (6000) begin
      if (c.randomize() != 1) ok = 0;
      count[c.x][c.y]++;
    end
    foreach (count[i, j])
      if (i < j) begin
        if (!near(count[i][j], 1000)) ok = 0;
      end
      else if (count[i][j] != 0) ok = 0;
    if (ok) $display("solutions: ok");
    else $display("solutions: wrong");
  end
endmodule
