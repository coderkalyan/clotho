// 10.4, Table 10-1: each partial target writes the selected part and nothing else.
module top;
  logic [7:0] down;
  logic [0:7] up;
  logic [3:0][7:0] packed_arr;
  logic [7:0] mem [0:3];
  int i;

  initial begin
    down = 8'h00;
    down[3] = 1;
    $display("bit %b", down);
    down[6:5] = 2'b10;
    $display("part %b", down);

    up = 8'h00;
    up[3:5] = 7;
    $display("ascending part %b", up);

    packed_arr = 32'h11223344;
    packed_arr[2:1] = 16'habcd;
    $display("packed slice %h", packed_arr);

    mem = '{8'h11, 8'h22, 8'h33, 8'h44};
    i = 2;
    mem[i] = 8'hff;
    $display("word %h %h %h %h", mem[0], mem[1], mem[2], mem[3]);
    mem[1][3:0] = 4'ha;
    $display("part of word %h %h %h %h", mem[0], mem[1], mem[2], mem[3]);
  end
endmodule
