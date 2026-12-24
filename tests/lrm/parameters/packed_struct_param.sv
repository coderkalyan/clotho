// 6.20.2, 6.22.3: a packed structure parameter takes a pattern or a plain vector, and keeps its members.
package p;
  typedef struct packed {logic [3:0] a, b;} k_t;
endpackage
module m #(parameter p::k_t K = '{a: 3, b: 5});
  logic [K.a-1:0] v;
  task show();
    $display("%0d %0d %0d", K.a, K.b, $bits(v));
  endtask
endmodule
module top;
  m u0();
  m #(8'h67) u1();
  initial begin
    u0.show();
    u1.show();
  end
endmodule
