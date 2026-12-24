// 4.9.6, Tables 28-3, 28-5 and 28-6: 2-state data and enables give the 0 and 1 entries of the
// tables, while the output and the other inputs stay 4-state.
module top;
  bit d, e;
  bit [3:0] v;
  logic l;
  wire o1, o2, o3, o4, o5, o6;
  bufif1 g1 (o1, d, e);
  notif0 g2 (o2, d, e);
  nmos   g3 (o3, d, e);
  and    g4 (o4, d, l);
  xor    g5 (o5, d, l);
  and    g6 (o6, v[2], 1'b1);
  task show;
    #1 $display("d=%b e=%b l=%b : bufif1=%b notif0=%b nmos=%b and=%b xor=%b select=%b",
                d, e, l, o1, o2, o3, o4, o5, o6);
  endtask
  initial begin
    d = 1'b1; e = 1'b1; l = 1'b1; v = 4'b0100; show;
    d = 1'b1; e = 1'b0; l = 1'bx; v = 4'b1011; show;
    d = 1'b0; e = 1'b1; show;
  end
endmodule
