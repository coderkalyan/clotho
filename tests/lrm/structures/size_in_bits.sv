// 20.6.2: $bits of an unpacked structure counts the bits of its data, without
// padding and with 4-state bits once, and is a constant.
module t;
  typedef struct {
    logic     valid;
    bit [8:1] data;
  } MyType;
  typedef bit [$bits(MyType):1] MyBits;
  struct {
    byte   c;
    int    i;
    MyType m[2];
  } s;
  MyBits b;

  initial begin
    b = '1;
    $display("%0d %b", $bits(MyType), b);
    $display("%0d", $bits(s));
  end
endmodule
