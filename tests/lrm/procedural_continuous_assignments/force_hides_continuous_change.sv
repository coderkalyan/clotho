// 10.6.2: a force overrides the continuous assignment of a variable while its
// right-hand side changes, and release brings back the current value.
module top;
  logic [3:0] a = 4'd5;
  logic [3:0] v;

  assign v = a;

  initial begin
    #1 force v = 4'd9;
    #1 a = 4'd6;
    #1 $display("a changed while forced: %0d", v);
    release v;
    #1 $display("released: %0d", v);
    a = 4'd7;
    #1 $display("a changed: %0d", v);
  end
endmodule
