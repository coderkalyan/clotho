// 6.7.1, 10.3.3, 28.16: until the first value of a delayed driver of part of a net arrives,
// the other bits of the net have the value of their own drivers, or z. The bits that the
// delayed driver names are not read before then.
module top;
  logic [1:0] a = 2'b01;
  wire [3:0] w, v;
  assign #5 w[1:0] = a;
  assign w[3:2] = 2'b10;
  assign #5 v[1:0] = a;
  initial begin
    #1 $display("%0d driven: %b undriven: %b", $time, w[3:2], v[3:2]);
    #5 $display("%0d driven: %b undriven: %b", $time, w, v);
    $finish;
  end
endmodule
