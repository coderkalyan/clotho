// A port can be a structure or a union.
typedef union { int i; shortreal f; } num_t;
typedef struct { bit isfloat; num_t n; } tagged_st;

module mh1(input var int in1, input var shortreal in2, input var num_t in3,
           output tagged_st out1, output tagged_st out2);
  always_comb begin
    out1.isfloat = 1'b0;
    out1.n.i = in1 + in3.i;
  end
  always_comb begin
    out2.isfloat = 1'b1;
    out2.n.f = in2;
  end
endmodule

module top;
  int a;
  shortreal b;
  num_t c;
  tagged_st o1, o2;
  mh1 u(a, b, c, o1, o2);
  initial begin
    a = 5;
    b = 2.5;
    c.i = 7;
    #1;
    $display("%b %0d", o1.isfloat, o1.n.i);
    $display("%b %.2f", o2.isfloat, o2.n.f);
  end
endmodule
