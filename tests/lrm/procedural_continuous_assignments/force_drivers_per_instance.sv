// 10.6.2, 6.6.1: one force statement in two instances acts on the net of each. Release
// returns each net to the resolution of its own two drivers.
module unit_under_force(
  input logic [3:0] a,
  input logic [3:0] b,
  input logic [3:0] f,
  input var int id
);
  wire [3:0] w;

  assign w = a;
  assign w = b;

  initial begin
    #1;
    #(id);
    $display("%0d driven %b", id, w);
    force w = f;
    #1 $display("%0d forced %b", id, w);
    release w;
    #1 $display("%0d released %b", id, w);
  end
endmodule

module top;
  unit_under_force x(.a(4'b0011), .b(4'bzzzz), .f(4'b1001), .id(1));
  unit_under_force y(.a(4'b0101), .b(4'b0110), .f(4'b0010), .id(10));
endmodule
