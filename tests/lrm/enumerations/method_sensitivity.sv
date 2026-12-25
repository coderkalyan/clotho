// 6.19.5, 10.3.2, 9.2.2.2.1: the variable a method is called on is an operand, so its change
// updates a continuous assignment and an always_comb.
module top;
  typedef enum {red, green, blue} color_t;
  color_t c, n, p;
  string s;
  assign n = c.next();
  assign s = c.name();
  always_comb p = c.prev();
  initial begin
    #1 c = green;
    #1 $display("next %0d, name %s, prev %0d", n, s, p);
    c = blue;
    #1 $display("next %0d, name %s, prev %0d", n, s, p);
  end
endmodule
