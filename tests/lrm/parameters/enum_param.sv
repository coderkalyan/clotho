// 6.20.2: a parameter of an enum type takes a name or a value cast to it, and keeps the enum type.
package p;
  typedef enum {RED, GREEN = 5, BLUE} color_t;
endpackage
module m #(parameter p::color_t C = p::RED);
  p::color_t v;
  task show();
    v = C;
    $display("%s", v.name());
  endtask
endmodule
module top;
  m u0();
  m #(p::BLUE) u1();
  m #(p::color_t'(5)) u2();
  initial begin
    u0.show();
    u1.show();
    u2.show();
  end
endmodule
