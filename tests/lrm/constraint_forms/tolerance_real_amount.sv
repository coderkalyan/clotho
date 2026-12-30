// A real tolerance converted to the integral type of A is truncated (11.4.13).
module t;
  class C;
    rand int x;
    constraint k { x inside {[7 +/- 1.75]}; }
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
