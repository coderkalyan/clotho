// If a weight is a function of a random variable, that variable is solved first, and the weight is
// the result for its new value (18.5.3, 18.5.11).
module t;
  class C;
    rand bit [1:0] w;
    rand bit x;
    function int same(bit [1:0] v);
      return v;
    endfunction
    constraint c { x dist {0 := same(w), 1 := 1}; }
  endclass

  C c;
  int count[4][2];
  bit ok;

  // By the Hoeffding bound a count of 4000 calls is this far from its expected value with
  // probability below 5e-9.
  function automatic bit near(int n, int expected);
    return n > expected - 200 && n < expected + 200;
  endfunction

  // Each w has probability 1/4. If w were solved together with x, w=0 would have 1/7.
  initial begin
    c = new;
    ok = 1;
    repeat (4000) begin
      if (c.randomize() != 1) ok = 0;
      count[c.w][c.x]++;
    end
    if (count[0][0] != 0) ok = 0;
    for (int i = 0; i < 4; i++) begin
      if (!near(count[i][0], 1000 * i / (i + 1))) ok = 0;
      if (!near(count[i][1], 1000 / (i + 1))) ok = 0;
    end
    if (ok) $display("weights: ok");
    else $display("weights: wrong");
  end
endmodule
