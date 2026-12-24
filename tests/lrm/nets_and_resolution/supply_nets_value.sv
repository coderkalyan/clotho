// 28.15.3, 28.12.2: a supply net has supply strength, so a gate of supply strength and the
// opposite value conflicts with it.
// The last line rests on a ruling on 10.3.4: a strength on a continuous assignment to a
// supply net is legal but has no effect.
module top;
  supply0 e, g;
  supply1 f, h;
  buf (supply1, supply0) g1 (e, 1'b1);
  buf (supply1, supply0) g2 (f, 1'b0);
  assign (supply1, supply0) g = 1'b1;
  assign (supply1, supply0) h = 1'b0;
  initial begin
    #1;
    $display("supply gate %b %b", e, f);
    $display("supply assignment %b %b", g, h);
  end
endmodule
