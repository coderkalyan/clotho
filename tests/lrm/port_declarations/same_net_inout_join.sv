// Two inout ports on one internal net join the different nets connected to them.
module same_port(.a(i), .b(i));
  inout i;
endmodule

module top;
  logic d;
  wire w1, w2, w3, w4, c1, c2;
  assign w1 = d;
  assign w4 = d;
  assign c1 = d;
  assign c2 = ~d;
  same_port u1(.a(w1), .b(w2));
  same_port u2(.a(w3), .b(w4));
  same_port u3(.a(c1), .b(c2));
  initial begin
    d = 1'b1;
    repeat (2) begin
      #1;
      $display("driven %b", d);
      $display("  a to b %b, b to a %b", w2, w3);
      $display("  opposite drivers: %b %b", c1, c2);
      d = 1'b0;
    end
  end
endmodule
