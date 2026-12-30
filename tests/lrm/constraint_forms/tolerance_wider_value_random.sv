// The range has the type of A, also where A is random (11.4.13).
module t;
  class C;
    rand bit [7:0] x;
    rand bit [3:0] a;
    constraint k { a == 14; x inside {[a +/- 3]}; }
  endclass

  C c;
  int lo = 1000, hi = -1000, bad = 0;

  initial begin
    c = new;
    repeat (2000) begin
      if (c.randomize() != 1) bad++;
      else begin
        if (int'(c.x) < lo) lo = int'(c.x);
        if (int'(c.x) > hi) hi = int'(c.x);
        
      end
    end
    $display("failed %0d, x from %0d to %0d", bad, lo, hi);
  end
endmodule
