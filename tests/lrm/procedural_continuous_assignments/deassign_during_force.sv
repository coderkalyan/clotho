// 10.6.2: deassign does not end a force. The release then finds no active assign,
// so the variable keeps the forced value.
module top;
  logic [3:0] a = 4'd5;
  logic [3:0] v;

  initial begin
    assign v = a;
    #1 force v = 4'd9;
    #1 deassign v;
    v = 4'd3;
    #1 $display("written while forced: %0d", v);
    release v;
    #1 $display("released: %0d", v);
    a = 4'd6;
    #1 $display("a changed: %0d", v);
  end
endmodule
