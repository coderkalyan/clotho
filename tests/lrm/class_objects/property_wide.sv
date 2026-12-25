// 8.5: wide vectors, unknown bits and mixed structures are kept whole in a
// property and in an assignment from one object to another.
class C;
  typedef struct { logic [63:0] a; int b; } pair_t;
  bit [127:0] v;
  logic [199:0] l;
  pair_t s;
endclass

module top;
  C a = new;
  C b = new;

  initial begin
    a.v = {4{32'h89ab_cdef}};
    a.l = {8'bxxxx_0101, 64'h0123_4567_89ab_cdef, 128'h1};
    a.s.a = 64'hfedc_ba98_7654_3210;
    a.s.b = -7;
  end

  initial begin
    #1;
    b.v = a.v;
    b.l = a.l;
    b.s = a.s;
    $display("equal %0d %0d", b.v == a.v, b.l === a.l);
    b.v[127] = 1'b0;
    $display("bit 127 differs, equal %0d", b.v == a.v);
    b.l[199] = 1'b0;
    $display("bit 199 is not x, equal %0d", b.l === a.l);
    $display("structure %h %0d", b.s.a, b.s.b);
    $display("first object %h %b", a.v, a.l[199:192]);
  end
endmodule
