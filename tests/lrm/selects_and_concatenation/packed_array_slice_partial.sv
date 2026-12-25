// 11.5.1, 7.4.5: a slice of packed elements partly out of range reads x for the
// missing elements, and a write changes only the elements that exist.
module t;
  logic [3:0][7:0] p = 32'h1122_3344;
  int              i;
  initial begin
    i = 3;
    $display("above %h", p[i +: 2]);
    i = -1;
    $display("below %h", p[i +: 2]);
    i = 3;
    p[i +: 2] = 16'hABCD;
    $display("write %h", p);
  end
endmodule
