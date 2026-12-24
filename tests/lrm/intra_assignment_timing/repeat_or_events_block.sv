// Blocking: edges of two signals at the same simulation time count as two events.
// Ruling on 9.4.5: both count without a suspension between them, although the expansion in
// Table 9-3 could miss the second.
module t;
  bit phi1 = 0, phi2 = 1;
  int r = 1;
  initial r = repeat (2) @(posedge phi1 or negedge phi2) 2;
  initial begin
    #5 phi1 = 1;
    phi2 = 0;
    #1 $display("t=6 blocking r=%0d", r);
  end
endmodule
