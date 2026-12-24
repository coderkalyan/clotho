// `default_nettype sets the type of the implicit nets that follow it, until the
// next one (22.8). Two drivers tell the types apart, or one that drives z.
`default_nettype wire
module m_wire;   assign w = 1'b1, w = 1'b0; endmodule
`default_nettype tri
module m_tri;    assign w = 1'b1, w = 1'b0; endmodule
`default_nettype wand
module m_wand;   assign w = 1'b1, w = 1'b0; endmodule
`default_nettype triand
module m_triand; assign w = 1'b1, w = 1'b0; endmodule
`default_nettype wor
module m_wor;    assign w = 1'b1, w = 1'b0; endmodule
`default_nettype trior
module m_trior;  assign w = 1'b1, w = 1'b0; endmodule
`default_nettype tri0
module m_tri0;   assign w = 1'bz; endmodule
`default_nettype tri1
module m_tri1;   assign w = 1'bz; endmodule
`default_nettype wire
module t;
  m_wire u1();
  m_tri u2();
  m_wand u3();
  m_triand u4();
  m_wor u5();
  m_trior u6();
  m_tri0 u7();
  m_tri1 u8();
  initial begin
    #1;
    $display("wire %b", u1.w);
    $display("tri %b", u2.w);
    $display("wand %b", u3.w);
    $display("triand %b", u4.w);
    $display("wor %b", u5.w);
    $display("trior %b", u6.w);
    $display("tri0 %b", u7.w);
    $display("tri1 %b", u8.w);
  end
endmodule
