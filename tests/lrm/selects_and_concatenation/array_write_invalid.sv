// 7.4.5: a write to a memory at an invalid address changes no word.
module t;
  logic [7:0] m [0:1] = '{8'h5A, 8'h5A};
  integer     i;
  initial begin
    i = 2;
    m[i] = 8'hFF;
    $display("above %h %h", m[0], m[1]);
    i = -1;
    m[i] = 8'hFF;
    $display("below %h %h", m[0], m[1]);
    i = 'x;
    m[i] = 8'hFF;
    $display("unknown %h %h", m[0], m[1]);
  end
endmodule
