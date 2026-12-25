// 6.19.5.1, 6.19.5.2: first and last go by the order of declaration, not by value, and do
// not depend on the value of the variable.
module top;
  typedef enum {HIGH = 5, LOW = 1, MID = 3} e_t;
  e_t v;
  initial begin
    v = MID;
    $display("%0d %0d", v.first(), v.last());
    v = e_t'(9);
    $display("%0d %0d", v.first(), v.last());
  end
endmodule
