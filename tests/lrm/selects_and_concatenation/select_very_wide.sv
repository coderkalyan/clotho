// 11.5.1, 7.4.1: a packed array can have 65536 bits, and every one of them can
// be addressed. The count of ones shows a bit written anywhere else.
module t;
  logic [65535:0] v;
  int             i;
  initial begin
    v = '0;
    i = 65535;
    v[i] = 1'b1;
    $display("last %b %b ones=%0d", v[i], v[65535], $countones(v));
    v = '0;
    i = 0;
    v[i] = 1'b1;
    $display("first %b %b ones=%0d", v[i], v[0], $countones(v));
    v = '0;
    i = 32760;
    v[i +: 128] = 128'h00112233_44556677_8899aabb_ccddeeff;
    $display("middle variable %h ones=%0d", v[i +: 128], $countones(v));
    $display("middle constant %h", v[32887:32760]);
    v = '0;
    i = 32775;
    v[i -: 16] = 16'h1e2d;
    $display("down variable %h ones=%0d", v[i -: 16], $countones(v));
    $display("down constant %h", v[32775:32760]);
    v = '0;
    i = 40000;
    v[i +: 96] = 96'h0123_xxxx_zzzz_4567_89ab_cdef;
    i = 39996;
    $display("unknown variable %h", v[i +: 104]);
    $display("unknown constant %h", v[40095:40000]);
    v = '0;
    i = 65532;
    v[i +: 8] = 8'ha6;
    $display("above %h ones=%0d", v[i +: 8], $countones(v));
    v = '0;
    i = -4;
    v[i +: 8] = 8'ha6;
    $display("below %h ones=%0d", v[i +: 8], $countones(v));
  end
endmodule
