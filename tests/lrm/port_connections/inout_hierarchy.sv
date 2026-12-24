// 23.3.3, 4.9.6: inout connections compose, so a driver at any level of one
// branch reaches a net two levels down in another, and conflicts with its own
// child's driver as with any other.
module leaf(inout wire p, input en, input d);
  assign p = en ? d : 1'bz;
endmodule

module mid(inout wire p, input en, input d, input mid_en, input mid_d);
  assign p = mid_en ? mid_d : 1'bz;
  leaf l(p, en, d);
endmodule

module top;
  logic ea = 1'b1, eb = 1'b0, em = 1'b0;
  wire w;
  mid a(w, ea, 1'b1, em, 1'b0);
  mid b(w, eb, 1'b0, 1'b0, 1'b0);

  initial begin
    #1 $display("leaf of a %b %b %b", a.l.p, w, b.l.p);
    eb = 1'b1;
    #1 $display("both leaves %b %b %b", a.l.p, w, b.l.p);
    ea = 1'b0;
    #1 $display("leaf of b %b %b %b", a.l.p, w, b.l.p);
    ea = 1'b1;
    eb = 1'b0;
    em = 1'b1;
    #1 $display("a and its leaf %b %b %b", a.l.p, w, b.l.p);
    ea = 1'b0;
    #1 $display("a alone %b %b %b", a.l.p, w, b.l.p);
  end
endmodule
