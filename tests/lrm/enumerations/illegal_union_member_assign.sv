// 6.19.4: an integer assigned to an enumeration needs a cast, in a union as elsewhere.
module top;
  typedef enum bit [1:0] {A, B, C} e_t;
  union packed {
    e_t e;
    bit [1:0] raw;
  } u;
  initial begin
    u.e = 2'd1;
    $display("done");
  end
endmodule
