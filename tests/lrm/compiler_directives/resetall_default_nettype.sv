// `resetall makes implicit nets wires again (22.3, 22.8).
`default_nettype wand
module m_wand;
  assign w = 1'b1, w = 1'b0;
endmodule
`resetall
module m_reset;
  assign w = 1'b1, w = 1'b0;
endmodule
module t;
  m_wand u1();
  m_reset u2();
  initial #1 $display("%b %b", u1.w, u2.w);
endmodule
