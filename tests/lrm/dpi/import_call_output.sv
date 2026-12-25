// 35.6.1: an output is copied out with the conversion of an assignment.
// frexp(0.125) is 0.5 * 2**-2.
module t;
  import "DPI-C" function real frexp(input real x, output int e);
  import "DPI-C" function real modf(input real x, output real whole);
  real m, r;
  int e, i;
  int list [0:2];
  logic [7:0] narrow;
  longint wide;
  initial begin
    m = frexp(8.0, e);
    $display("same type %0.2f %0d", m, e);
    m = frexp(8.0, list[1]);
    $display("element %0d %0d %0d", list[0], list[1], list[2]);
    m = frexp(0.125, narrow);
    $display("narrow %0d", narrow);
    m = frexp(0.125, wide);
    $display("wide %0d", wide);
    m = frexp(0.125, r);
    $display("int to real %0.1f", r);
    m = modf(3.75, i);
    $display("real to int %0.2f %0d", m, i);
  end
endmodule
