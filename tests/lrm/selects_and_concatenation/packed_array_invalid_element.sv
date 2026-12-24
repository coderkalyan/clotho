// 11.5.1, 7.4.5: an element of a packed array at an invalid index reads x, so
// does any select of it, and a write to either does nothing.
module t;
  logic [3:0][7:0] p = 32'h0000_0000;
  integer          i;
  int              j = 2;
  task check(input string name);
    $display("%s read %b %b %b", name, p[i], p[i][j], p[i][j +: 2]);
    p[i] = 8'hFF;
    p[i][j] = 1'b1;
    p[i][j +: 2] = 2'b11;
    $display("%s write %h", name, p);
  endtask
  initial begin
    i = 4;
    check("above");
    i = -1;
    check("below");
    i = 'x;
    check("unknown");
  end
endmodule
