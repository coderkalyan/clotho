// A tolerance range is a range: with := each of its 3 values has the weight (18.5.3, 11.4.13).
module t;
  class C;
    rand bit [2:0] x;
    constraint c { x dist {[4 +/- 1] := 1, 0 := 1}; }
  endclass

  C c;
  int count[8];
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
    foreach (count[i])
      if (i == 0 || (i >= 3 && i <= 5)) begin
        if (!near(count[i], 1000)) ok = 0;
      end
      else if (count[i] != 0) ok = 0;
    if (ok) $display("weights: ok");
    else $display("weights: wrong");
  end
endmodule
