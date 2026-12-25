// A pending assignment to a property keeps its object strongly reachable.
class C;
  int x = 0;
endclass
module t;
  C h, g;
  weak_reference #(C) w;
  initial begin
    h = new;
    w = new(h);
    h.x <= #5 7;
    h = null;
    #3 g = w.get();
    if (g == null) $display("object lost");
    else #3 $display("x=%0d", g.x);
  end
endmodule
