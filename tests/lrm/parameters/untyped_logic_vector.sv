// 6.20.2: an untyped parameter with an integral value is a logic vector, whatever type the value has.
module m #(parameter P = 0);
  var type(P) x;
  task show(string name);
    x = 'x;
    $display("%s %0d %b", name, P, x);
  endtask
endmodule
module top;
  typedef enum bit [1:0] {A, B} e_t;
  typedef struct packed {bit [3:0] a, b;} s_t;
  m #(B) u1();
  m #(byte'(-5)) u2();
  m #(s_t'(8'h67)) u3();
  initial begin
    u1.show("enum");
    u2.show("2-state");
    u3.show("packed structure");
  end
endmodule
