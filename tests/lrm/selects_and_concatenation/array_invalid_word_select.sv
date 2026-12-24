// 11.5.2, 7.4.5: a valid select of a word at an invalid address reads bits of
// x, and a write through it changes no word.
module t;
  logic [7:0] m [0:1] = '{8'hFF, 8'hFF};
  int         i = 2;
  initial begin
    $display("bit %b", m[i][0]);
    $display("part %b", m[i][3:0]);
    m[i][0] = 1'b0;
    $display("write %h %h", m[0], m[1]);
  end
endmodule
