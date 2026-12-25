// 7.4.6, 11.4.5: whole dynamic arrays compare by the values of all their elements.
module test;
  int a[];
  int b[];
  initial begin
    a = new[3];
    b = new[3];
    a[0] = 1;
    b[0] = 1;
    a[2] = 3;
    b[2] = 3;
    $display("%b %b", a == b, a != b);
    b[2] = 4;
    $display("%b %b", a == b, a != b);
  end
endmodule
