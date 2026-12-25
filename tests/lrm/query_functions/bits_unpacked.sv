// 20.6.2: the data bits of an unpacked type, without padding.
module top;
  typedef struct {
    logic     valid;
    bit [8:1] data;
  } MyType;
  typedef struct {
    byte   b;
    MyType m;
    int    w[2];
  } Outer;
  MyType a[3];
  Outer  o;
  bit    flags[5];
  initial begin
    $display("struct type %0d", $bits(MyType));
    $display("array of struct %0d", $bits(a));
    $display("nested %0d", $bits(o));
    $display("array of bit %0d", $bits(flags));
  end
endmodule
