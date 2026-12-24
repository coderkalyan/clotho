// Two inout ports on one internal net may be connected to one outside net, or only
// one of them may be connected.
module same_port(.a(i), .b(i));
  inout i;
endmodule

module top;
  logic d;
  wire both, second;
  assign both = d;
  assign second = d;
  same_port u1(.a(both), .b(both));
  same_port u2(.b(second));
  initial begin
    d = 1'b1;
    repeat (2) begin
      #1;
      $display("driven %b", d);
      $display("  one outside net: outside %b, inside %b", both, u1.i);
      $display("  a unconnected: inside %b", u2.i);
      d = 1'b0;
    end
  end
endmodule
