// An explicit port has a name outside the module and an expression inside it, here a
// bit-select. The port beside it is implicit and named by its identifier.
module renamed(f, .g(h[1]));
  output f;
  input [1:0] h;
  assign f = ~h[1];
endmodule

module top;
  logic g;
  wire y;
  renamed u(.g(g), .f(y));
  initial begin
    g = 1'b1;
    #1;
    $display("h=%b f=%b", u.h, y);
    g = 1'b0;
    #1;
    $display("h=%b f=%b", u.h, y);
  end
endmodule
