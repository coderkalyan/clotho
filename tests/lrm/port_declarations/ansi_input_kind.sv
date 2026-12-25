// An input port is a net unless var is written, even with an explicit data type.
// Unconnected, a net port is z and a variable port has its initial value, x.
module m(input a, input [1:0] b, input logic c, input integer d,
         input var e, input var integer f, input wire integer g);
  initial begin
    #1;
    $display("no type      %b", a);
    $display("range        %b", b);
    $display("logic        %b", c);
    $display("integer      %h", d);
    $display("var          %b", e);
    $display("var integer  %h", f);
    $display("wire integer %h", g);
  end
endmodule

module top;
  m u();
endmodule
