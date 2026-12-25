// 11.5.1, 7.4.5, 10.4.2: the same bounds hold in a packed array too wide for a
// machine word, for the element and for the bits within it, in 4-state and
// 2-state arrays, and for blocking and nonblocking writes. That a part-select
// of a 2-state array reads 0 here, and not x, is a ruling on 11.5.1.
module t;
  logic [63:0][127:0] w;
  bit   [63:0][127:0] b;
  integer             i;
  int                 j;
  task check(input string name);
    w = '0;
    b = '1;
    $display("%s logic read %b %b", name, w[i][j], w[i][j +: 2]);
    $display("%s bit read %b %b", name, b[i][j], b[i][j +: 2]);
    w[i][j] = 1'b1;
    w[i][j +: 2] = 2'b11;
    b[i][j] = 1'b0;
    b[i][j +: 2] = 2'b00;
    $display("%s blocking unchanged %b %b", name, w === '0, b === '1);
    w = '0;
    b = '1;
    w[i][j] <= 1'b1;
    w[i][j +: 2] <= 2'b11;
    b[i][j] <= 1'b0;
    b[i][j +: 2] <= 2'b00;
    #1 $display("%s nonblocking unchanged %b %b", name, w === '0, b === '1);
  endtask
  initial begin
    j = 70;
    i = 64;
    check("above");
    i = -1;
    check("below");
    i = 'x;
    check("unknown");
    w = '0;
    j = 126;
    w[3] = 128'h80000000_00000000_00000000_00000000;
    $display("inner read %b", w[3][j +: 4]);
    w[3][j +: 4] = 4'b1101;
    $display("inner write %b ones=%0d", w[3][127:126], $countones(w));
    w = '0;
    i = 63;
    j = 127;
    w[i][j] = 1'b1;
    $display("last bit %b ones=%0d", w[63][127], $countones(w));
  end
endmodule
