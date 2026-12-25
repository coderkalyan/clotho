// 7.12.3, 7.4.2: an unpacked array of nets is an unpacked array and can be reduced.
module top;
  wire [7:0] w[3];
  int y;
  assign w[0] = 8'd3;
  assign w[1] = 8'd4;
  assign w[2] = 8'd5;
  initial begin
    #1 y = w.sum();
    $display("y=%0d", y);
  end
endmodule
