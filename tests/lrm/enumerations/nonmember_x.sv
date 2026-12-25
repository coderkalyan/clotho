// 6.19.5.3, 6.19.5.4, 6.19.5.6: a value with x or z is no member of an enumeration whose
// members are all known. Its name is empty, and next and prev return the default, x.
module top;
  typedef enum logic [1:0] {IDLE, RUN, DONE} e_t;
  e_t v;
  initial begin
    $display("initial %b [%s] %b %b", v, v.name(), v.next(), v.prev());
    v = e_t'(2'b0x);
    $display("x bit %b [%s] %b %b", v, v.name(), v.next(), v.prev());
    v = e_t'(2'bz1);
    $display("z bit %b [%s] %b %b", v, v.name(), v.next(), v.prev());
    v = e_t'(2'b11);
    $display("known %b [%s] %b %b", v, v.name(), v.next(), v.prev());
  end
endmodule
