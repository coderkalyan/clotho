// 10.10, 7.6: a concatenation assigned to a slice is formed first, then writes the slice and nothing else.
module top;
  byte a [0:4] = '{8'h10, 8'h11, 8'h12, 8'h13, 8'h14};
  byte d [];
  int i = 3;
  initial begin
    a[1:3] = {a[2:3], a[0]};
    $display("constant slice %h %h %h %h %h", a[0], a[1], a[2], a[3], a[4]);
    a[i +: 2] = {8'hAA, 8'hBB};
    $display("moving slice %h %h %h %h %h", a[0], a[1], a[2], a[3], a[4]);
    d = '{8'h20, 8'h21, 8'h22, 8'h23};
    d[1:2] = {8'hCC, 8'hDD};
    $display("dynamic array %0d: %h %h %h %h", d.size(), d[0], d[1], d[2], d[3]);
  end
endmodule
