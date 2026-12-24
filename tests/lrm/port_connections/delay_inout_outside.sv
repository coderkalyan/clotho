// 23.3.3.7, Table 23-1, 28.16: a wand outside dominates the wire of an inout port,
// and its delay applies to a driver inside the module. The value the wand still
// holds is no driver of it, so the 0 does not keep the 1 from arriving. Only the
// wand is read: unmerged, the wire inside has no delay.
module child(inout wire p, input d);
  assign p = d;
endmodule

module top;
  logic d = 1'b0;
  wand #5 w;
  child c(w, d);

  initial begin
    #10 $display("settled %b", w);
    d = 1'b1;
    #4 $display("after 4: %b", w);
    #2 $display("after 6: %b", w);
  end
endmodule
