// 6.7.1, 11.5.1: a driver of a select drives the bits that the select names, and no others.
module top;
  wire [1:0][3:0] m;
  wire [2:0][7:0] t;
  wire [2:0][3:0] n;
  wire [0:3] a;
  wire [7:4] h;
  assign m[1] = 4'b1zz0;
  assign m[1][2:1] = 2'b01;
  assign m[0][3-:2] = 2'b10;
  assign m[0][0+:2] = 2'b0z;
  assign t = 24'h555555;
  assign t[1] = 8'haa;
  assign n[2][3] = 1'b1;
  assign n[0][2] = 1'b0;
  assign n[0][0] = 1'b1;
  assign a[0] = 1'b1;
  assign a[2:3] = 2'b01;
  assign h[5+:2] = 2'b10;
  initial begin
    #1;
    $display("two dimensions %b", m);
    $display("whole and element %h", t);
    $display("single bits %b", n);
    $display("ascending %b", a);
    $display("nonzero base %b", h);
  end
endmodule
