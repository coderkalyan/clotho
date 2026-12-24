// 6.6.6, 28.15.3: supply nets have supply strength: a strong driver cannot override it, and
// a gate of supply strength and the opposite value conflicts with it (28.12.2).
// The last line rests on a ruling on 10.3.4: a strength on a continuous assignment to a
// supply net is legal but has no effect.
module top;
  supply0 a, c, e, g;
  supply1 b, d, f, h;
  assign c = 1'b1;
  assign d = 1'b0;
  buf (supply1, supply0) g1 (e, 1'b1);
  buf (supply1, supply0) g2 (f, 1'b0);
  assign (supply1, supply0) g = 1'b1;
  assign (supply1, supply0) h = 1'b0;
  initial begin
    #1;
    $display("undriven %v %v", a, b);
    $display("strong %v %v", c, d);
    $display("supply gate %v %v", e, f);
    $display("supply assignment %v %v", g, h);
  end
endmodule
