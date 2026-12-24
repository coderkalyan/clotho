// 20.9, 6.24.3: the argument may be any bit-stream type; all elements of an
// unpacked array and all members of an unpacked structure are counted.
module top;
  typedef struct {
    logic [3:0] a;
    bit [2:0] b;
  } pair_t;
  pair_t s;
  logic [3:0] m [3];
  initial begin
    s.a = 4'b1x1z;
    s.b = 3'b101;
    $display("struct ones %0d", $countones(s));
    $display("struct zeros %0d", $countbits(s, '0));
    $display("struct unknown %0d", $countbits(s, 'x, 'z));
    m[0] = 4'b0000;
    m[1] = 4'b0z00;
    m[2] = 4'b0001;
    $display("array onehot %b", $onehot(m));
    $display("array isunknown %b", $isunknown(m));
    m[0] = 4'b1000;
    $display("array onehot0 %b", $onehot0(m));
  end
endmodule
