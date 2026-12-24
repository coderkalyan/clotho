// Blocking: real, string and class handle values are held through the delay.
class C;
endclass
module t;
  real r, v = 1.5;
  string s, w = "old";
  C h, g, first;
  initial begin
    first = new;
    g = first;
    r = #2 v;
    s = #2 w;
    h = #2 g;
    $display("%0.2f %s %b", r, s, h == first);
  end
  initial begin
    #1 v = 2.5;
    #2 w = "new";
    #2 g = null;
  end
endmodule
