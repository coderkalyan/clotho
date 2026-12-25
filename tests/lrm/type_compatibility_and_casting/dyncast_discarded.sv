// $cast inside void'( ) is still the function form, so an invalid cast is silent.
module top;
  typedef enum {red, green, blue} colors_t;
  colors_t col = blue;
  initial begin
    void'($cast(col, 10));
    $display("discarded %0d", col);
  end
endmodule
