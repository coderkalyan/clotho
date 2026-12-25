// 20.6.1: the name of the self-determined type of an expression.
module top;
  int  a[3];
  int  i;
  real r;
  struct {shortint f;} s;
  initial begin
    $display("element %s", $typename(a[1]));
    $display("member %s", $typename(s.f));
    $display("int + real %s", $typename(i + r));
    $display("literal %s", $typename(2.5));
  end
endmodule
