// 6.19, 7.2.1: an enumeration is a field of a packed structure with the width of its base
// type, and a vector assigned to the structure sets it to any value.
module top;
  typedef enum bit [1:0] {A, B, C} e_t;
  struct packed {
    e_t e;
    bit [3:0] n;
  } s;
  initial begin
    s = 6'b10_0001;
    $display("%0d [%s] %0d", s.e, s.e.name(), s.n);
    s = 6'b11_0101;
    $display("%0d [%s] %0d", s.e, s.e.name(), s.n);
    s.e = B;
    $display("%b", s);
  end
endmodule
