module top;
  bit [7:0] x;
  bit [7:0] y;
  bit [15:0] m [2][2];
  initial begin
    x = 8'h12;
    y = 8'h34;
    m = '{default: {x, y}};
    $display("%h %h %h %h", m[0][0], m[0][1], m[1][0], m[1][1]);
    $finish;
  end
endmodule
