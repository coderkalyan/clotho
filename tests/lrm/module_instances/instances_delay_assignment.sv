// 23.3.2, 9.4.5: an intra-assignment delay that reads an input port is that of its own
// instance. Both assignments start at time 1 and take effect at time 3 in a, 5 in b.
module late(input logic [7:0] d, input logic [7:0] x);
  logic [7:0] q = 8'd0, r = 8'd0;
  initial begin
    #1;
    q <= #(d) x;
    r = #(d) x;
  end
endmodule

module top;
  late a(8'd2, 8'd10);
  late b(8'd4, 8'd20);
  initial begin
    #4;
    $display("time 4, nonblocking: %0d %0d", a.q, b.q);
    $display("time 4, blocking: %0d %0d", a.r, b.r);
    #2;
    $display("time 6, nonblocking: %0d %0d", a.q, b.q);
    $display("time 6, blocking: %0d %0d", a.r, b.r);
  end
endmodule
