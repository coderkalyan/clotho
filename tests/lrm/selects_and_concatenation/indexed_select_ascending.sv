// 11.5.1: in a [0:31] vector +: still ascends in address, so the base is the
// most significant bit: b[0 +: 8] is b[0:7] and b[15 -: 8] is b[8:15].
module t;
  logic [0:31] b = 32'h89AB_CDEF;
  int          i;
  initial begin
    $display("constant %h %h", b[0 +: 8], b[15 -: 8]);
    i = 8;
    $display("up %h", b[i +: 8]);
    i = 23;
    $display("down %h", b[i -: 8]);
  end
endmodule
