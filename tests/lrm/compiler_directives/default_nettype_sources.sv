// The default net type is also that of the nets implied by a gate terminal list
// and by a port connection (22.8, 6.10).
module drive_one(output logic o);
  assign o = 1'b1;
endmodule
module drive_zero(output logic o);
  assign o = 1'b0;
endmodule
`default_nettype wor
module t;
  buf b1(p, 1'b1);
  buf b2(p, 1'b0);
  drive_one u1(.o(q));
  drive_zero u2(.o(q));
  initial #1 $display("%b %b", p, q);
endmodule
