// 28.11, 28.12.2: an unknown value has its strength0 in the 0 part and its strength1 in the 1
// part. With one of them highz it is H or L.
module top;
  wire (strong1, weak0) a = 1'bx;
  wire (weak1, pull0) b = 1'bx;
  wire (pull1, pull0) c = 1'bx;
  wire (strong1, highz0) h = 1'bx;
  wire (highz1, weak0) l = 1'bx;
  initial begin
    #1;
    $display("both parts %v %v %v", a, b, c);
    $display("highz0 %v", h);
    $display("highz1 %v", l);
  end
endmodule
