// All values in the set of inside are equally probable, however many ranges they are in and
// however large those are (18.5.3, 11.4.13).
module t;
  class C;
    rand bit [3:0] x;
    constraint c { x inside {1, 6, [4:6], [5:7], 6}; }
  endclass

  C c;
  int count[16];
  bit ok;

  // Each of the 5 values is expected 1000 times. By the Chernoff bound the probability that
  // any count is outside 800 to 1200 is below 5e-8.
  initial begin
    c = new;
    ok = 1;
    repeat (5000) begin
      if (c.randomize() != 1) ok = 0;
      count[c.x]++;
    end
    foreach (count[i])
      if (i == 1 || (i >= 4 && i <= 7)) begin
        if (count[i] < 800 || count[i] > 1200) ok = 0;
      end
      else if (count[i] != 0) ok = 0;
    if (ok) $display("uniform: ok");
    else $display("uniform: wrong");
  end
endmodule
