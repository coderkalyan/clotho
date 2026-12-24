// 6.7.1, 10.3.3, 28.16: until the first value of a delayed driver of part of a net arrives,
// the other bits of the net have the value of their own drivers, or z; here every bit of
// that part has a second driver at z. The bits of the part are not read before then.
module top;
  logic [1:0] a = 2'b01, b = 2'bzz;
  wire [3:0] w, v;
  assign #5 w[1:0] = a;
  assign w[1:0] = b;
  assign w[3:2] = 2'b10;
  assign #5 v[1:0] = a;
  assign v[1:0] = b;
  initial begin
    #1 $display("%0d driven: %b undriven: %b", $time, w[3:2], v[3:2]);
    #5 $display("%0d driven: %b undriven: %b", $time, w, v);
    $finish;
  end
endmodule
