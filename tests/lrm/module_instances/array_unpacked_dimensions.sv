// 23.3.3.5: the slowest varying dimensions of an unpacked array select the instance and
// the remaining ones form the array connected to its port.
module top;
  logic [3:0] i[2][3][2];
  wire [7:0] o[2][3];
  join2 u[2][3](o, i);
  initial begin
    for (int a = 0; a < 2; a++)
      for (int b = 0; b < 3; b++)
        for (int c = 0; c < 2; c++)
          i[a][b][c] = 4'(a * 6 + b * 2 + c);
    #1;
    $display("0: %h %h %h", o[0][0], o[0][1], o[0][2]);
    $display("1: %h %h %h", o[1][0], o[1][1], o[1][2]);
  end
endmodule

module join2(output wire [7:0] o, input logic [3:0] i[2]);
  assign o = {i[0], i[1]};
endmodule
