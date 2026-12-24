// %u and %z write an unpacked structure member by member in declaration order,
// unlike a packed one, whose LSB comes first, and an unpacked union by its first
// member. Each word reads the same in either byte order; for the codes of %z see
// raw_four_value.
module top;
  typedef struct {
    logic [31:0] a;
    logic [31:0] b;
  } pair_t;
  typedef union {
    logic [31:0] a;
    logic [63:0] b;
  } either_t;
  pair_t s, z;
  either_t u;
  initial begin
    s.a = 32'h41424241;
    s.b = 32'h43444443;
    z.a = {4{8'b0xz0_0z1x}};
    z.b = {4{8'b0xz0_00z1}};
    u.a = 32'h41424241;
    $display("struct %u", s);
    $display("struct x %z", z);
    $display("union %u", u);
  end
endmodule
