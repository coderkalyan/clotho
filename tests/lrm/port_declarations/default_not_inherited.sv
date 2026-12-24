// A port inherits direction, kind and data type from the port before it, but not
// its default value.
module m(input wire [3:0] a = 4'h9, b);
  initial begin
    #1;
    $display("%h %h", a, b);
  end
endmodule

module top;
  m u();
endmodule
