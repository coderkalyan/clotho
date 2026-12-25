// 6.19, 8.25: each specialization of a class has an enumeration of its own, with values from
// its parameters; the methods go by these.
class Base #(int N = 1);
  typedef enum {LOW = N, HIGH} level_t;
endclass

module top;
  Base#(3)::level_t a;
  Base#(10)::level_t b;
  initial begin
    $display("members %0d %0d", Base#(3)::HIGH, Base#(10)::HIGH);
    a = Base#(3)::LOW;
    a = a.next();
    $display("next %s %0d", a.name(), a);
    b = Base#(10)::LOW;
    b = b.next();
    $display("next %s %0d", b.name(), b);
  end
endmodule
