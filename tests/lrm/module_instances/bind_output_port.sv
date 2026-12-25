// 23.11, 23.3.3.2: an output port of a bound instance drives a net of the target, and the
// target's own logic follows it.
module tgt #(parameter int ID = 0);
  logic [7:0] v = ID;
  wire [7:0] w;
  wire [7:0] z = w * 8'd2;
endmodule

module drv(input logic [7:0] a, output wire [7:0] y);
  assign y = a + 8'd1;
endmodule

module top;
  tgt #(1) a();
  tgt #(4) b();
  bind tgt drv d(v, w);
  initial begin
    #1 $display("at start: %0d %0d", a.z, b.z);
    a.v = 8'd7;
    #1 $display("after a change: %0d %0d", a.z, b.z);
  end
endmodule
