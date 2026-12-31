// A weight can be a randc variable, although the expression cannot. It is solved first, so it
// keeps its cycle, and x follows the weights for its value (18.5.3, 18.4.2).
module t;
  class C;
    randc bit [1:0] w;
    rand bit x;
    constraint c { x dist {0 := w, 1 := 1}; }
  endclass

  C c;
  int count[4][2];
  bit ok;

  // By the Hoeffding bound a count of 1000 calls is this far from its expected value with
  // probability below 5e-9.
  function automatic bit near(int n, int expected);
    return n > expected - 100 && n < expected + 100;
  endfunction

  // 4000 calls are 1000 cycles of w.
  initial begin
    c = new;
    ok = 1;
    repeat (4000) begin
      if (c.randomize() != 1) ok = 0;
      count[c.w][c.x]++;
    end
    if (count[0][0] != 0) ok = 0;
    for (int i = 0; i < 4; i++) begin
      if (count[i][0] + count[i][1] != 1000) ok = 0;
      if (!near(count[i][0], 1000 * i / (i + 1))) ok = 0;
    end
    if (ok) $display("weights: ok");
    else $display("weights: wrong");
  end
endmodule
