// 23.3.3.8, 10.7: the sign of the connected expression, not of the port,
// decides how a narrow value is extended into the port.
module signed_port(input signed [7:0] p);
endmodule

module unsigned_port(input [7:0] p);
endmodule

module top;
  logic [3:0] u = 4'b1000;
  logic signed [3:0] s = 4'b1000;
  signed_port a(u);
  unsigned_port b(s);

  initial begin
    #1 $display("unsigned to signed port %b", a.p);
    $display("signed to unsigned port %b", b.p);
  end
endmodule
