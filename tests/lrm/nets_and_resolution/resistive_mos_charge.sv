// Table 28-8, charge storage strengths: small stays small.
module top;
  logic d;
  trireg (large) l;
  trireg (medium) m;
  trireg (small) s;
  wire wl, wm, ws;
  assign l = d;
  assign m = d;
  assign s = d;
  rnmos n1 (wl, l, 1'b1);
  rnmos n2 (wm, m, 1'b1);
  rnmos n3 (ws, s, 1'b1);
  initial begin
    d = 1'b1;
    #1 d = 1'bz;
    #1 $display("%v %v %v", wl, wm, ws);
  end
endmodule
