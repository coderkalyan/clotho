// Nonblocking: real and class handle values are held through the delay.
class C;
endclass
module t;
  real r = 0.0, v = 1.5;
  C h, g, first;
  initial begin
    first = new;
    g = first;
    r <= #2 v;
    h <= #2 g;
    v = 2.5;
    g = null;
    #1 $display("t=1 %0.2f %b", r, h == first);
    #2 $display("t=3 %0.2f %b", r, h == first);
  end
endmodule
