// 23.3.3.7.1, its example: an interconnect net merges with the nets of all the
// instances on it. One wand among them makes the whole net a wand, whichever
// instance comes first, and the wire ports are that net too.
module dut1(inout wire w);
  assign w = 1'b1;
endmodule

module dut2(inout wand w);
  assign w = 1'b0;
endmodule

module top;
  interconnect a;
  dut1 a1(a);
  dut2 a2(a);

  interconnect b;
  dut2 b2(b);
  dut1 b1(b);

  initial begin
    #1 $display("wire first %b %b", a1.w, a2.w);
    $display("wand first %b %b", b1.w, b2.w);
  end
endmodule
