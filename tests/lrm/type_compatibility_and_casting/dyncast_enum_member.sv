// $cast of a vector to a packed structure checks its enumeration members: a value that no
// name has makes it fail and leaves the structure as it was.
module top;
  typedef enum bit [1:0] {RED = 1, BLUE = 2} color_t;
  typedef struct packed {
    color_t c;
    bit [3:0] n;
  } s_t;
  s_t s;
  int ok;
  initial begin
    ok = $cast(s, 6'b10_1010);
    $display("member %0d %b", ok, s);
    ok = $cast(s, 6'b11_0101);
    $display("outside %0d %b", ok, s);
  end
endmodule
