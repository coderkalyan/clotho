// A solution is as probable after itself as after any other: rand variables do not cycle
// through the solutions (18.4.1, 18.5.9).
module t;
  class C;
    rand bit [1:0] x;
    constraint c { x inside {1, 2}; }
  endclass

  C c;
  bit [1:0] previous;
  int repeats;
  bit ok;

  // Of 4000 calls 2000 are expected to repeat the previous value. By the Hoeffding bound the
  // probability of a count outside 1700 to 2300 is below 1e-18.
  initial begin
    c = new;
    ok = 1;
    if (c.randomize() != 1) ok = 0;
    previous = c.x;
    repeat (4000) begin
      if (c.randomize() != 1) ok = 0;
      if (c.x == previous) repeats++;
      previous = c.x;
    end
    if (repeats < 1700 || repeats > 2300) ok = 0;
    if (ok) $display("repeats: ok");
    else $display("repeats: wrong");
  end
endmodule
