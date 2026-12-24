// 28.3, 4.9.6: each module instance and each generate block has its own primitives and nets,
// and a gate output passes through ports to the gates of the next instance.
module inverter (input wire i, output wire o);
  wire m;
  buf g1 (m, i);
  not g2 (o, m);
endmodule

module top;
  logic [1:0] a;
  wire [1:0] x, y;
  wire [4:0] c;
  inverter u0 (a[0], x[0]);
  inverter u1 (a[1], x[1]);
  for (genvar k = 0; k < 2; k++) begin : stage
    wire m;
    buf g1 (m, a[k]);
    not g2 (y[k], m);
  end
  assign c[0] = a[0];
  for (genvar k = 0; k < 4; k++) begin : link
    inverter u (c[k], c[k+1]);
  end
  initial begin
    a = 2'b01;
    #1 $display("a=%b module=%b generate=%b chain=%b", a, x, y, c);
    a = 2'b10;
    #1 $display("a=%b module=%b generate=%b chain=%b", a, x, y, c);
  end
endmodule
