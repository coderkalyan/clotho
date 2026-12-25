// 6.19.3, 6.19.4: a member of another enumeration needs a cast, though its base is the same.
module top;
  typedef enum {red, green, blue} color_t;
  typedef enum {Mo, Tu, We} day_t;
  color_t c;
  initial begin
    c = Tu;
    $display("done");
  end
endmodule
