// Explicit port names are separate from the names inside the module: port a is
// the internal b, and port b the internal a.
module swapped(.a(b), .b(a));
  input [1:0] b;
  output [1:0] a;
  assign a = ~b;
endmodule

module top;
  wire [1:0] y;
  swapped u(.a(2'b01), .b(y));
  initial begin
    #1;
    $display("port b %b", y);
    $display("internal a %b, internal b %b", u.a, u.b);
  end
endmodule
