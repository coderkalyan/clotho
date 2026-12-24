// 6.19.5, 11.2.1: a method may be called on an identifier that is constant, such as a member.
module top;
  typedef enum {red, green, blue} color_t;
  initial $display("%s %0d", green.name(), green.next());
endmodule
