// 6.19.4, 11.5.1: an enumeration with a vector base has the bits of the base, to read and to
// write; a written bit is not checked against the members.
module top;
  enum logic [1:0] {A = 2, B = 1} v;
  initial begin
    v = A;
    $display("read %b %b", v[1], v[0]);
    v[0] = 1'b1;
    $display("written %b [%s]", v, v.name());
    v[1] = 1'b0;
    $display("written %b [%s]", v, v.name());
  end
endmodule
