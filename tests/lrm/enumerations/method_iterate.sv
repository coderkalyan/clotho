// 6.19.5.7: the loop over all members, with the methods called without parentheses.
module top;
  typedef enum {red, green, blue, yellow} color_t;
  color_t c = c.first;
  initial
    forever begin
      $display("%s : %0d", c.name, c);
      if (c == c.last) break;
      c = c.next;
    end
endmodule
