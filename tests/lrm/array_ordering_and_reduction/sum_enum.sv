// 7.12.3: the result has the enumerated element type, so an enum variable takes it uncast,
// also when the value is no member.
module top;
  typedef enum {A = 1, B = 2, C = 4} letter_t;
  letter_t a[2] = '{A, B};
  letter_t s;
  initial begin
    s = a.sum();
    $display("s=%0d", s);
  end
endmodule
