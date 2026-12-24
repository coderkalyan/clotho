// 6.19.4: a cast converts the expression to the base type, here dropping bits above two, and
// does not check that the result is a member.
module top;
  typedef enum bit [1:0] {A, B, C} e_t;
  e_t v;
  int i;
  initial begin
    i = 5;
    v = e_t'(i);
    $display("member %0d [%s]", v, v.name());
    i = 7;
    v = e_t'(i);
    $display("no member %0d [%s]", v, v.name());
    i = 6;
    i = e_t'(i);
    $display("to int %0d", i);
  end
endmodule
