// 23.3.3, 10.7: a net joined to an input net of another width is still assigned
// to it: missing upper bits are zero, not undriven, and extra ones are dropped.
module wide(input wire [7:0] p);
endmodule

module narrow(input wire [3:0] p);
endmodule

module top;
  wire [3:0] n = 4'hA;
  wire [3:0] floating;
  wire [7:0] m = 8'hC5;
  wide a(n);
  wide b(floating);
  narrow c(m);

  initial begin
    #1 $display("extended %b", a.p);
    $display("extended z %b", b.p);
    $display("truncated %b", c.p);
  end
endmodule
