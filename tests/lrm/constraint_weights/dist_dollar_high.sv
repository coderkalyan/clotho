// A range can end at $, the highest value of the type of the expression: [1:$] has the 3 values
// 1, 2 and 3 for a signed type of 3 bits (18.5.3, 11.4.13).
module t;
  class C;
    rand bit signed [2:0] x;
    constraint c { x dist {[1:$] := 1, -4 := 1}; }
  endclass

  C c;
  int count[-4:3];
  bit ok;

  // By the Hoeffding bound a count of 4000 calls is this far from its expected value with
  // probability below 5e-9.
  function automatic bit near(int n, int expected);
    return n > expected - 200 && n < expected + 200;
  endfunction

  // If $ were 7, the range would have 7 values and -4 would be expected 500 times.
  initial begin
    c = new;
    ok = 1;
    repeat (4000) begin
      if (c.randomize() != 1) ok = 0;
      count[c.x]++;
    end
    foreach (count[i])
      if (i >= 1 || i == -4) begin
        if (!near(count[i], 1000)) ok = 0;
      end
      else if (count[i] != 0) ok = 0;
    if (ok) $display("weights: ok");
    else $display("weights: wrong");
  end
endmodule
