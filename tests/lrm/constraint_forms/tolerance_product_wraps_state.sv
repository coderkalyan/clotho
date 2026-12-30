// A*B has the width of A and B: 5000 is 136 in 8 bits, whose hundredth truncates to 1
// (11.4.13, 11.6.1).
module t;
  class C;
    rand bit [7:0] x;
    bit [7:0] a = 100, b = 50;
    constraint k {  x inside {[a +%- b]}; }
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
