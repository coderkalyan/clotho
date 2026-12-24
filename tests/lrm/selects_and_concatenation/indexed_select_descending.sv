// 11.5.1: +: ascends and -: descends from the base. In a [31:0] vector the
// base is the least significant bit of the first and the most of the second.
module t;
  logic [31:0] a = 32'h89AB_CDEF;
  int          i;
  initial begin
    $display("constant %h %h", a[0 +: 8], a[15 -: 8]);
    i = 1;
    $display("up %h", a[8*i +: 8]);
    i = 23;
    $display("down %h", a[i -: 8]);
  end
endmodule
