// 6.19.3: an integer needs a cast, even one that is the value of a member.
module top;
  typedef enum {red, green, blue} color_t;
  color_t c;
  initial begin
    c = 1;
    $display("done");
  end
endmodule
