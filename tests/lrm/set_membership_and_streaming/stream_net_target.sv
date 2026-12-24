// A.8.5, 11.4.14: a stream unpacks into variables; a net_lvalue has no stream form.
module top;
  logic [15:0] src;
  wire [7:0] a, b;
  assign {>>{a, b}} = src;
endmodule
