// 6.19.4, 10.8: each arm of a conditional operator is assigned to the enumeration; the
// integer arm needs a cast, though the other arm is a member.
module top;
  typedef enum {red, green, blue} color_t;
  color_t c;
  bit b;
  initial begin
    c = b ? red : 1;
    $display("done");
  end
endmodule
