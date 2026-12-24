// An explicit port can be a concatenation, here 78 bits wide. Its first name gets the
// first bits.
module m(.a({b, c, d}));
  input [2:0] b;
  input [69:0] c;
  input [4:0] d;
endmodule

module top;
  logic [77:0] v;
  m u(.a(v));
  initial begin
    v = {3'b101, 70'h2a0123456789abcdef, 5'b10011};
    #1;
    $display("%b %h %b", u.b, u.c, u.d);
    v = {3'b010, 70'h15fedcba9876543210, 5'b01100};
    #1;
    $display("%b %h %b", u.b, u.c, u.d);
  end
endmodule
