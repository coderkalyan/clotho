// 10.6.2: a force overrides an active assign, and release reestablishes it. A release
// with no force in effect does not end the assign.
module top;
  logic [3:0] a = 4'd5;
  logic [3:0] v;

  initial begin
    assign v = a;
    #1 force v = 4'd9;
    #1 $display("forced: %0d", v);
    a = 4'd6;
    #1 $display("a changed while forced: %0d", v);
    release v;
    #1 $display("released: %0d", v);
    a = 4'd7;
    #1 $display("a changed: %0d", v);
    release v;
    v = 4'd3;
    #1 $display("released again and written: %0d", v);
    a = 4'd8;
    #1 $display("a changed again: %0d", v);
  end
endmodule
