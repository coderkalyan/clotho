// 6.6, 6.7.1: a net without a driver is z.
module top;
  wire w;
  tri t;
  wand wa;
  triand ta;
  wor wo;
  trior to;
  uwire u;
  initial begin
    #1;
    $display("wire %b", w);
    $display("tri %b", t);
    $display("wand %b", wa);
    $display("triand %b", ta);
    $display("wor %b", wo);
    $display("trior %b", to);
    $display("uwire %b", u);
  end
endmodule
