// The variables of a list are solved together: the 3 legal values of {a, b} are equally
// probable (18.5.9).
module t;
  class C;
    rand bit a, b;
    rand bit [1:0] c, d;
    constraint values { !(a && b); a -> c == 0; b -> d == 0; }
    constraint order { solve a, b before c, d; }
  endclass

  C c;
  int count[2][2];
  bit ok;

  // By the Hoeffding bound a count of 4000 calls is this far from its expected value with
  // probability below 5e-9.
  function automatic bit near(int n, int expected);
    return n > expected - 200 && n < expected + 200;
  endfunction

  // Without the ordering {a, b} is 0 in 2/3 of the calls. If a were solved before b, a would be
  // 1 in 1/2 of the calls.
  initial begin
    c = new;
    ok = 1;
    repeat (4000) begin
      if (c.randomize() != 1) ok = 0;
      count[c.a][c.b]++;
    end
    if (!near(count[0][0], 1333)) ok = 0;
    if (!near(count[0][1], 1333)) ok = 0;
    if (!near(count[1][0], 1333)) ok = 0;
    if (count[1][1] != 0) ok = 0;
    if (ok) $display("order: ok");
    else $display("order: wrong");
  end
endmodule
