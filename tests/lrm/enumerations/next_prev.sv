// 6.19.5.3, 6.19.5.4: next and prev step by the order of declaration, wrap at the ends and
// leave the variable as it is.
module top;
  typedef enum {HIGH = 5, LOW = 1, MID = 3} e_t;
  e_t v;
  initial begin
    v = HIGH;
    $display("%0d %0d %0d", v.prev(), v, v.next());
    v = LOW;
    $display("%0d %0d %0d", v.prev(), v, v.next());
    v = MID;
    $display("%0d %0d %0d", v.prev(), v, v.next());
  end
endmodule
