// 6.6.7, 10.6.2: a net with a user-defined nettype can be forced as a whole. When
// released it returns to the resolved value. Two such nets joined by a port are one net
// (23.3.3), so a force on the port reaches both.
nettype logic [3:0] nt;

module child (input nt p);
endmodule

module top;
  logic [3:0] a = 4'd5;
  nt n;

  assign n = a;
  child u (.p(n));

  initial begin
    #1 force n = 4'd9;
    #1 a = 4'd6;
    #1 $display("forced: %0d", n);
    release n;
    #1 $display("released: %0d", n);
    force u.p = 4'd10;
    #1 $display("port forced: %0d %0d", n, u.p);
    release u.p;
    #1 $display("port released: %0d %0d", n, u.p);
  end
endmodule
