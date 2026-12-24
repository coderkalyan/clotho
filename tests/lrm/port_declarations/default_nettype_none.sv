// With no default net type, ports that are variables or have a net type are legal, and
// so is a non-ANSI port whose net or variable is declared separately.
`default_nettype none
module ansi(input wire a, input var b, output logic c);
  assign c = a ^ b;
endmodule

module nonansi(a, c);
  input a;
  output c;
  wire a;
  logic c;
  assign c = ~a;
endmodule

module top;
  wire y1, y2;
  ansi u1(.a(1'b1), .b(1'b0), .c(y1));
  nonansi u2(.a(1'b1), .c(y2));
  initial begin
    #1;
    $display("ANSI %b", y1);
    $display("non-ANSI %b", y2);
  end
endmodule
