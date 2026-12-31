// The dist of a contained random object applies in the call for the outer object. Two objects of one
// class are independent of each other (18.5.3, 18.5.8, 18.5.9).
module t;
  class In;
    rand bit x;
    constraint c { x dist {0 := 1, 1 := 3}; }
  endclass

  class Out;
    rand In a, b;
    function new();
      a = new;
      b = new;
    endfunction
  endclass

  Out o;
  int count[2][2];
  bit ok;

  // By the Hoeffding bound a count of 4000 calls is this far from its expected value with
  // probability below 5e-9.
  function automatic bit near(int n, int expected);
    return n > expected - 200 && n < expected + 200;
  endfunction

  // If the two objects shared one choice, both would be 0 in 1000 calls and never differ.
  initial begin
    o = new;
    ok = 1;
    repeat (4000) begin
      if (o.randomize() != 1) ok = 0;
      count[o.a.x][o.b.x]++;
    end
    if (!near(count[0][0], 250) || !near(count[0][1], 750)) ok = 0;
    if (!near(count[1][0], 750) || !near(count[1][1], 2250)) ok = 0;
    if (ok) $display("weights: ok");
    else $display("weights: wrong");
  end
endmodule
