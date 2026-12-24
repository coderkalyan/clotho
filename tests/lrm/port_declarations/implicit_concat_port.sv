// A concatenation without a port name is one port, as wide as its parts together,
// and follows them.
module complex_ports({c, d}, .e(f));
  output [3:0] c;
  output [7:0] d;
  input f;
  assign c = f ? 4'ha : 4'h5;
  assign d = f ? 8'hbc : 8'h43;
endmodule

module top;
  logic f;
  wire [11:0] w;
  complex_ports u(w, f);
  initial begin
    f = 1'b1;
    #1;
    $display("%h", w);
    f = 1'b0;
    #1;
    $display("%h", w);
  end
endmodule
