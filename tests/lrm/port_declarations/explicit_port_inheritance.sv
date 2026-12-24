// An explicit port takes only the direction of the port before it, and passes only
// the direction on. The port after it is a one-bit net again.
module mh22(input var integer p_a, .p_b(s_b), p_c);
  logic [5:0] s_b;
  initial begin
    #1;
    $display("p_b %b", s_b);
    $display("p_c %0d bit, %b", $bits(p_c), p_c);
  end
endmodule

module out(output wire [3:0] a, .b(r), c);
  logic [1:0] r;
  assign a = 4'h5;
  initial r = 2'b10;
  assign c = 1'b1;
endmodule

module top;
  logic [3:0] a;
  logic [1:0] b;
  logic c;
  mh22 u1(.p_a(1), .p_b(6'b101010), .p_c());
  out u2(.a(a), .b(b), .c(c));
  initial begin
    #2;
    $display("outputs %h %b %b", a, b, c);
  end
endmodule
