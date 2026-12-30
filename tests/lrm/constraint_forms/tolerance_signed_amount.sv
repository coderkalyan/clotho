// type(A)'(B) extends B by its own sign, and the bounds are swapped (11.4.13).
module t;
  class C;
    rand bit [7:0] x, a;
    rand bit signed [2:0] b;
    constraint k { a == 100; b == -2; x inside {[a +/- b]}; }
  endclass

  C c;
  int lo = 1000, hi = -1000, bad = 0;

  initial begin
    c = new;
    repeat (500) begin
      if (c.randomize() != 1) bad++;
      else begin
        if (int'(c.x) < lo) lo = int'(c.x);
        if (int'(c.x) > hi) hi = int'(c.x);
        
      end
    end
    $display("failed %0d, x from %0d to %0d", bad, lo, hi);
  end
endmodule
