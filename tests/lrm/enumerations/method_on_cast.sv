// 6.19.5, A.8.2, A.8.4: a method may be called on a cast to the enumerated type.
module top;
  typedef enum {red, green, blue} color_t;
  int i;
  initial begin
    i = 2;
    $display("%s", color_t'(i).name());
  end
endmodule
