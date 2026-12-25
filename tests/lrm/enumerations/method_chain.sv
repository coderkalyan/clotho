// 6.19.5: next returns the enumerated type, so a method may be called on its result (A.8.2:
// a method is called on any primary, a call among them).
module top;
  typedef enum {A = 3, B = 1, C = 2} e_t;
  e_t v;
  initial begin
    v = A;
    $display("%s", v.next().name());
    $display("%0d", v.next().next());
  end
endmodule
