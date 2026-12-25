// 7.4.6, 11.5.2: an element of a dynamic array can be read, written and updated in whole
// or by bits, leaving its other bits and the other elements alone.
module test;
  logic [7:0] d[];
  int i;
  initial begin
    d = new[2];
    i = 1;
    d[i] = 8'ha5;
    $display("%b %h", d[i][7], d[i][3:0]);
    d[i][3:0] = 4'h0;
    $display("%h %h", d[0], d[1]);
    d[i][1] = 1'b1;
    d[i] += 8'd4;
    d[i]++;
    $display("%h %h", d[0], d[1]);
  end
endmodule
