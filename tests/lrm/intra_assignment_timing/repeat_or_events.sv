// Edges of two signals at the same simulation time count as two events.
module t;
  bit phi1 = 0, phi2 = 1;
  int a = 1, b = 2, data = 2, q = 1;
  initial begin
    q <= repeat (a + b) @(posedge phi1 or negedge phi2) data;
    #5 phi1 = 1;
    phi2 = 0;
    #1 $display("t=6 q=%0d", q);
    #4 phi2 = 1;
    #1 $display("t=11 q=%0d", q);
    #4 phi2 = 0;
    #1 $display("t=16 q=%0d", q);
  end
endmodule
