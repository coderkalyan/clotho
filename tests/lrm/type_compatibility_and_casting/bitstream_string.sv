// In a bit-stream cast a string is a dynamic array of bytes, so it can be filled from the middle.
module top;
  typedef struct {byte head; string s; byte tail;} text_t;
  text_t t;
  initial begin
    t = text_t'(32'h03686921);
    $display("%h %s %0d %h", t.head, t.s, t.s.len(), t.tail);
  end
endmodule
