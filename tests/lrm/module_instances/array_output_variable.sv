// 28.3.6, 6.5: the outputs of an array of instances can be connected to a variable, as each
// instance drives other bits of it.
module top;
  logic [3:0] a, y;
  invert u[3:0](a, y);
  initial begin
    a = 4'b1000;
    #1 $display("y=%b", y);
    a = 4'b0110;
    #1 $display("y=%b", y);
  end
endmodule

module invert(input logic i, output logic o);
  assign o = ~i;
endmodule
