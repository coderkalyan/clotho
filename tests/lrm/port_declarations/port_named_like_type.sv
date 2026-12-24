// A single name after the direction is the port's name, even if a type has that
// name. In the second module the port list is non-ANSI for the same reason.
typedef logic [7:0] T;

module ansi(input T, output wire y);
  assign y = ~T;
  initial $display("ansi %0d", $bits(T));
endmodule

module nonansi(T, y);
  input [1:0] T;
  output [1:0] y;
  assign y = ~T;
endmodule

module top;
  wire y1;
  wire [1:0] y2;
  ansi u1(.T(1'b0), .y(y1));
  nonansi u2(.T(2'b01), .y(y2));
  initial begin
    #1;
    $display("%b %b", y1, y2);
  end
endmodule
