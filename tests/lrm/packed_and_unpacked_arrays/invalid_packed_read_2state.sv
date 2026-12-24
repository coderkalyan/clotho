module top;
  bit [1:0][7:0] p;
  int i;
  initial begin
    p = 16'hFFFF;
    i = 2;
    $display("element 2: %h", p[i]);
    i = -1;
    $display("element -1: %h", p[i]);
    i = 8;
    $display("bit 8 of element 0: %b", p[0][i]);
    i = 1;
    $display("1 +: 2: %h", p[i +: 2]);
    i = 2;
    $display("2 +: 2: %h", p[i +: 2]);
  end
endmodule
